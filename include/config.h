#pragma once

// --- Audio ---
#define SAMPLE_RATE     44100
#define QUEUE_BUFFERS   53      // max for Teensy 4.1
#define MIC_GAIN        20.0f   // software boost for INMP441 — raise if too quiet, lower if clipping

// --- GPIO ---
#define HOOK_PIN        2       // Hook switch / button: INPUT_PULLUP, LOW = active
#define LED_PIN         3       // Status LED: HIGH = recording

// --- Storage ---
// Directory on the SD card where recordings are saved.
// Used as fallback when the RTC has not been set (year < 2020).
// If the RTC is valid the firmware uses the date automatically: YYYYMMDD/
#define RECORD_DIR      "MESSAGES"

// --- Timing ---
#define DEBOUNCE_MS     50      // Hook switch debounce window (ms)
