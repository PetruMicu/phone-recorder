# Wedding Message Recorder — Architecture

## MCU Choice: Teensy 4.1

Chosen over ESP32 because:
- Built-in SD slot (no extra wiring, no SPI conflicts)
- Dedicated hardware I2S peripheral for INMP441
- Teensy Audio Library — battle-tested queue-based recording
- More SRAM (1 MB) for large audio buffers

---

## Prototype vs Final Hardware

| Function | Prototype | Final |
|---|---|---|
| Trigger | Pushbutton (momentary, normally open) | Original phone hook switch |
| Recording LED | 5mm LED + 220Ω resistor | Same (internal to phone chassis) |
| Power | USB from laptop / PC | LiPo 3.7V → MT3608 (5V) → VIN |
| Microphone | INMP441 on breadboard | INMP441 mounted in handset |
| Storage | SD card in Teensy built-in slot | Same |

---

## Pinout

### INMP441 → Teensy 4.1

| INMP441 Pin | Teensy 4.1 Pin | Notes |
|---|---|---|
| VDD | 3.3V | 3.3V only — do not connect to 5V |
| GND | GND | |
| SD (data out) | 7 | I2S1_RX (hardware I2S data) |
| WS (word select) | 20 | I2S1_LRCLK |
| SCK (bit clock) | 21 | I2S1_BCLK |
| L/R | GND | Selects left channel — MUST be GND |

### Controls & Indicators → Teensy 4.1

| Component | Teensy Pin | Wiring | Mode |
|---|---|---|---|
| Hook switch / Button | 2 | One leg → Pin 2, other leg → GND | INPUT_PULLUP |
| Status LED | 3 | Pin 3 → 220Ω → LED anode, cathode → GND | OUTPUT |

### SD Card

| Interface | Notes |
|---|---|
| BUILTIN_SDCARD | Uses Teensy 4.1 internal SD slot, no extra wiring |

### Power (Prototype)

```
USB-C (laptop) → Teensy USB port → onboard 3.3V regulator feeds INMP441
```

### Power (Final)

```
LiPo 3.7V
  └─▶ TP4056 USB-C (charging)
        └─▶ MT3608 boost (set to exactly 5.0V before connecting!)
              └─▶ Teensy 4.1 VIN
                    └─▶ onboard 3.3V regulator → INMP441 VDD
```

---

## Breadboard Wiring Diagram (Prototype)

```
Teensy 4.1
┌─────────────────────┐
│ 3.3V ───────────────┼──── INMP441 VDD
│ GND  ───────────────┼──── INMP441 GND, INMP441 L/R, Button GND leg, LED cathode
│ Pin 7  (I2S1_RX)   ─┼──── INMP441 SD
│ Pin 20 (I2S1_LRCLK)─┼──── INMP441 WS
│ Pin 21 (I2S1_BCLK) ─┼──── INMP441 SCK
│ Pin 2               ─┼──── Button → GND  (INPUT_PULLUP, LOW = pressed)
│ Pin 3               ─┼──── 220Ω → LED → GND
└─────────────────────┘
```

---

## State Machine

```
┌──────┐  button pressed (LOW)   ┌───────────┐
│ IDLE │ ───────────────────────▶│ RECORDING │
└──────┘                         └───────────┘
   ▲                                   │
   │                                   │ button released (HIGH)
   │          ┌────────┐               │
   └──────────│ SAVING │◀──────────────┘
              └────────┘
   flush queue → patch WAV header → close file
```

**Button behaviour in prototype:** press = handset lifted, release = handset down.
**Hook switch behaviour in final:** LOW = handset lifted (active-LOW, INPUT_PULLUP).
Logic is identical — no firmware change needed between prototype and final.

---

## Audio Pipeline

```
INMP441 (hardware I2S, 44100 Hz, 24-bit raw → 16-bit signed PCM)
  └─▶ AudioInputI2S          (Teensy Audio Library object)
        └─▶ AudioRecordQueue  (53 buffers × 128 samples = ~155 ms headroom)
              └─▶ loop() drains queue in 256-sample (512-byte) batches
                    └─▶ SD.write() → MSG_NNN.WAV
```

---

## WAV File Layout

```
Byte  0–3   "RIFF"
Byte  4–7   file size − 8  ← patched on close
Byte  8–11  "WAVE"
Byte 12–15  "fmt "
Byte 16–19  16 (chunk size)
Byte 20–21  1  (PCM)
Byte 22–23  1  (mono)
Byte 24–27  44100 (sample rate)
Byte 28–31  88200 (byte rate = sample_rate × 2)
Byte 32–33  2  (block align)
Byte 34–35  16 (bits per sample)
Byte 36–39  "data"
Byte 40–43  audio data size in bytes  ← patched on close
Byte 44+    raw 16-bit PCM samples, little-endian
```

---

## File Naming

- Pattern: `MSG_001.WAV` … `MSG_999.WAV`
- On boot: scan SD root for all `MSG_NNN.WAV`, find highest N, start from N+1
- If SD missing or full: LED blinks error pattern, no recording attempted

---

## Key Constants (`include/config.h`)

| Constant | Value | Purpose |
|---|---|---|
| `SAMPLE_RATE` | 44100 | Hz |
| `HOOK_PIN` | 2 | Hook switch / button GPIO |
| `LED_PIN` | 3 | Status LED GPIO |
| `DEBOUNCE_MS` | 50 | Software debounce window (ms) |
| `QUEUE_BUFFERS` | 53 | Max AudioRecordQueue buffers on Teensy 4.1 |

---

## Implementation Phases

| Phase | Goal | Status |
|---|---|---|
| P1 | PlatformIO init, toolchain verified | ✅ done |
| P2 | `platformio.ini` — lib_deps, build_flags | ⬜ |
| P3 | `include/config.h` — pin & constant definitions | ⬜ |
| P4 | Hook switch debounce — Serial output on press/release | ⬜ |
| P5 | I2S capture — verify AudioRecordQueue is filling | ⬜ |
| P6 | SD write — save raw PCM, confirm file on card | ⬜ |
| P7 | WAV header — open in Audacity, confirm intelligible audio | ⬜ |
| P8 | Auto-numbering on boot | ⬜ |
| P9 | Power test on LiPo | ⬜ |
| P10 | Fit into phone chassis | ⬜ |
