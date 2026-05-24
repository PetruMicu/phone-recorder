#include <Arduino.h>
#include <Audio.h>
#include <SD.h>
#include <SPI.h>
#include <MTP_Teensy.h>
#include <TimeLib.h>
#include "config.h"

// Low-level MTP event endpoint — declared in MTP_Teensy.h as extern "C"
extern "C" int usb_mtp_sendEvent(const void *buffer, uint32_t len, uint32_t timeout);

// Send a raw MTP store event (StoreRemoved 0x4005 or StoreAdded 0x4004)
// Packet layout: [length(4)] [type|code(4)] [txnID(4)] [storageID(4)]
static void sendMTPStoreEvent(uint16_t code) {
    uint32_t pkt[4] = {
        16,                                          // container length
        (uint32_t)(4 | ((uint32_t)code << 16)),     // type=4 (event), code
        0,                                           // transaction ID
        0x00010001                                   // storage ID for store 0
    };
    usb_mtp_sendEvent(pkt, 16, 200);
}

// Silence MTP_Teensy's internal debug printf (e.g. "setIndexStore: 0")
class NullStream : public Stream {
public:
    int available() override { return 0; }
    int read()      override { return -1; }
    int peek()      override { return -1; }
    size_t write(uint8_t) override { return 1; }
    size_t write(const uint8_t*, size_t n) override { return n; }
};
static NullStream nullStream;

// --- Audio objects ---
AudioInputI2S        i2s_in;
AudioAmplifier       amp;
AudioRecordQueue     queue;
AudioConnection      patchCord1(i2s_in, 0, amp,   0);
AudioConnection      patchCord2(amp,    0, queue, 0);

// --- State ---
enum State { IDLE, RECORDING };
static State state = IDLE;

// --- Debounce ---
static bool     lastRawHook   = HIGH;
static bool     stableHook    = HIGH;
static uint32_t debounceStart = 0;

// --- Recording ---
static File     wavFile;
static uint32_t totalSamples    = 0;
static uint32_t fileIndex       = 1;
static char     recordDir[16];       // e.g. "20260524" or RECORD_DIR fallback
static char     currentFilename[36]; // e.g. "/20260524/MSG_001.WAV"
static int16_t  maxAmp          = 0;
static bool     needsMTPRefresh = false;
static bool     fileOpen        = false;

// ---------------------------------------------------------------
// WAV helpers
// ---------------------------------------------------------------
static void writeWavHeader(File &f, uint32_t dataBytes) {
    uint32_t fileSize      = dataBytes + 36;
    uint32_t sampleRate    = SAMPLE_RATE;
    uint32_t byteRate      = SAMPLE_RATE * 2;
    uint32_t chunkSize     = 16;
    uint16_t audioFormat   = 1;
    uint16_t numChannels   = 1;
    uint16_t blockAlign    = 2;
    uint16_t bitsPerSample = 16;

    f.write((const uint8_t*)"RIFF",       4);
    f.write((uint8_t*)&fileSize,          4);
    f.write((const uint8_t*)"WAVE",       4);
    f.write((const uint8_t*)"fmt ",       4);
    f.write((uint8_t*)&chunkSize,         4);
    f.write((uint8_t*)&audioFormat,       2);
    f.write((uint8_t*)&numChannels,       2);
    f.write((uint8_t*)&sampleRate,        4);
    f.write((uint8_t*)&byteRate,          4);
    f.write((uint8_t*)&blockAlign,        2);
    f.write((uint8_t*)&bitsPerSample,     2);
    f.write((const uint8_t*)"data",       4);
    f.write((uint8_t*)&dataBytes,         4);
}

static void patchWavSizes(File &f, uint32_t dataBytes) {
    uint32_t fileSize = dataBytes + 36;
    f.seek(4);   f.write((uint8_t*)&fileSize,  4);
    f.seek(40);  f.write((uint8_t*)&dataBytes, 4);
}

// ---------------------------------------------------------------
// SD helpers
// ---------------------------------------------------------------
static void updateRecordDir() {
    time_t t = Teensy3Clock.get();
    if (year(t) >= 2020) {
        snprintf(recordDir, sizeof(recordDir), "%04d%02d%02d",
                 year(t), month(t), day(t));
    } else {
        strlcpy(recordDir, RECORD_DIR, sizeof(recordDir));
    }
    if (!SD.exists(recordDir)) SD.mkdir(recordDir);
}

static uint32_t findNextIndex() {
    uint32_t maxN = 0;
    File dir = SD.open(recordDir);
    if (!dir) return 1;
    while (true) {
        File entry = dir.openNextFile();
        if (!entry) break;
        const char *name = entry.name();
        if (strncmp(name, "MSG_", 4) == 0 && strlen(name) == 11) {
            uint32_t n = (uint32_t)atoi(name + 4);
            if (n > maxN) maxN = n;
        }
        entry.close();
    }
    dir.close();
    return maxN + 1;
}

// ---------------------------------------------------------------
// Hook switch
// ---------------------------------------------------------------
static bool readHook() {
    bool raw = digitalRead(HOOK_PIN);
    if (raw != lastRawHook) {
        lastRawHook   = raw;
        debounceStart = millis();
    }
    if ((millis() - debounceStart) >= DEBOUNCE_MS) {
        stableHook = raw;
    }
    return stableHook;
}

// ---------------------------------------------------------------
// Recording control
// ---------------------------------------------------------------
static void drainQueue() {
    while (queue.available() > 0) {
        int16_t *buf = queue.readBuffer();
        for (int i = 0; i < 128; i++) {
            int16_t v = buf[i] < 0 ? -buf[i] : buf[i];
            if (v > maxAmp) maxAmp = v;
        }
        wavFile.write((uint8_t*)buf, 128 * sizeof(int16_t));
        totalSamples += 128;
        queue.freeBuffer();
    }
}

static void startRecording() {
    snprintf(currentFilename, sizeof(currentFilename),
             "/%s/MSG_%03u.WAV", recordDir, (unsigned)fileIndex);

    wavFile = SD.open(currentFilename, FILE_WRITE);
    if (!wavFile) {
        Serial.print("ERROR: cannot open "); Serial.println(currentFilename);
        state = IDLE;  // abort — don't enter RECORDING with no file
        return;
    }
    fileOpen = true;
    writeWavHeader(wavFile, 0);
    totalSamples = 0;
    maxAmp = 0;
    queue.begin();
    digitalWrite(LED_PIN, HIGH);
    Serial.print("REC  -> "); Serial.println(currentFilename);
}

static void stopRecording() {
    if (!fileOpen) return;
    queue.end();
    drainQueue();
    uint32_t dataBytes = totalSamples * sizeof(int16_t);
    patchWavSizes(wavFile, dataBytes);
    wavFile.close();
    fileOpen = false;
    needsMTPRefresh = true;
    digitalWrite(LED_PIN, LOW);

    Serial.print("SAVED -> ");
    Serial.print(currentFilename);
    Serial.print("  ");
    Serial.print(totalSamples / SAMPLE_RATE);
    Serial.print("s  ");
    Serial.print(dataBytes / 1024);
    Serial.print(" KB  peak=");
    Serial.println(maxAmp);

    fileIndex++;
}

// ---------------------------------------------------------------
// Arduino entry points
// ---------------------------------------------------------------
void setup() {
    Serial.begin(115200);
    Serial.setTimeout(100);  // keep parseInt fast; never block audio

    AudioMemory(QUEUE_BUFFERS);
    amp.gain(MIC_GAIN);
    pinMode(HOOK_PIN, INPUT_PULLUP);
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LOW);

    Serial.println("Wedding Recorder BOOT");

    if (!SD.begin(BUILTIN_SDCARD)) {
        Serial.println("ERROR: SD init failed");
        while (true) {
            digitalWrite(LED_PIN, HIGH); delay(200);
            digitalWrite(LED_PIN, LOW);  delay(200);
        }
    }

    setSyncProvider([]() -> time_t { return Teensy3Clock.get(); });
    updateRecordDir();
    fileIndex = findNextIndex();
    Serial.print("SD OK  dir="); Serial.print(recordDir);
    Serial.print("  next=MSG_");
    char tmp[8]; snprintf(tmp, sizeof(tmp), "%03u", (unsigned)fileIndex);
    Serial.println(tmp);

    MTP.begin();
    MTP.PrintStream(&nullStream);
    MTP.addFilesystem(SD, "Recorder");
    Serial.println("Ready");
}

// ---------------------------------------------------------------
// RTC sync via Serial — send a Unix timestamp to set the clock.
// Only processed when IDLE so parseInt never stalls the audio loop.
// ---------------------------------------------------------------
static void handleSerialTime() {
    if (!Serial.available()) return;
    time_t t = (time_t)Serial.parseInt();
    while (Serial.available()) Serial.read();
    if (t > 1577836800UL) {  // sanity: after 2020-01-01
        Teensy3Clock.set(t);
        setTime(t);
        updateRecordDir();
        fileIndex = findNextIndex();
        Serial.print("RTC OK ");
        Serial.print(year());  Serial.print('-');
        Serial.print(month()); Serial.print('-');
        Serial.print(day());   Serial.print(' ');
        Serial.print(hour());  Serial.print(':');
        Serial.print(minute());Serial.print(':');
        Serial.print(second());
        Serial.print("  dir="); Serial.println(recordDir);
    } else {
        Serial.println("ERR: send Unix timestamp > 1577836800");
    }
}

void loop() {
    handleSerialTime();
    bool hook = readHook();

    if (state == IDLE && hook == LOW) {
        state = RECORDING;
        startRecording();
    }
    else if (state == RECORDING && hook == HIGH) {
        state = IDLE;
        stopRecording();
    }

    if (state == RECORDING) {
        drainQueue();
    } else {
        handleSerialTime();
        if (needsMTPRefresh && MTP) {
            needsMTPRefresh = false;
            MTP.useFilesystemForIndexList(SD);
            sendMTPStoreEvent(0x4005);  // StoreRemoved
            delay(20);
            sendMTPStoreEvent(0x4004);  // StoreAdded
        }
        MTP.loop();
    }
}
