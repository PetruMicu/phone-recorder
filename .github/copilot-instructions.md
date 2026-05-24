# Wedding Message Recorder — Project Instructions

## Project Summary
Firmware for a vintage rotary phone converted into a wedding guest message recorder.
Lifting the handset starts recording to SD card as a WAV file; hanging up stops and saves it.

---

## Hardware

| Component | Role | Notes |
|---|---|---|
| Teensy 4.1 | MCU | Built-in SD slot, hardware I2S |
| INMP441 | I2S MEMS microphone | Omnidirectional, left channel (L/R → GND) |
| SD card | Storage | Class 10 / UHS-I required |
| Hook switch | Trigger | Original phone hook switch, active-LOW with INPUT_PULLUP |
| Status LED | Indicator | Pin 13, ON while recording |
| TP4056 USB-C | LiPo charger | Use DW01A protected module |
| MT3608 | Boost converter | Set to exactly 5V before connecting Teensy VIN |
| LiPo 3.7V | Power | Main battery |

## Pin Assignments

| Signal | Teensy 4.1 Pin |
|---|---|
| INMP441 SD (data) | 8 (I2S1_RX) |
| INMP441 WS (word select / LRCLK) | 20 |
| INMP441 SCK (bit clock) | 21 |
| Hook switch | 2 |
| Status LED | 3 |

---

## Project Structure

```
recorder/
├── platformio.ini        # Board + library config
├── src/
│   └── main.cpp          # All firmware logic
├── include/
│   └── config.h          # Pin definitions, constants
├── lib/                  # Private libraries (empty)
├── test/                 # PlatformIO unit tests (empty)
└── REQUIREMENTS.md
```

---

## Software Architecture

### State Machine

```
IDLE
  │  hook switch LOW (lifted)
  ▼
RECORDING ──── hook switch HIGH (hung up) ──▶ SAVING ──▶ IDLE
```

### Audio Pipeline

```
INMP441 (I2S hardware)
  └─▶ AudioInputI2S        (Teensy Audio Library)
        └─▶ AudioRecordQueue  (128-sample blocks, 16-bit PCM)
                └─▶ SD file write (batch into 512-byte chunks)
```

### WAV File Strategy
- Format: 16-bit PCM, 44100 Hz, mono
- On recording start: open file, write placeholder WAV header (44 bytes)
- While recording: drain `AudioRecordQueue` in 256-sample (512-byte) batches
- On recording stop: seek to byte 4 and byte 40, patch the two size fields with real values

### File Naming
- Auto-increment: `MSG_001.WAV`, `MSG_002.WAV`, …, `MSG_999.WAV`
- On boot: scan SD for highest existing `MSG_NNN.WAV`, start from N+1

---

## Key Constants (see include/config.h)

| Constant | Value | Purpose |
|---|---|---|
| `SAMPLE_RATE` | 44100 | Audio sample rate (Hz) |
| `HOOK_PIN` | 2 | Hook switch GPIO |
| `LED_PIN` | 3 | Status LED GPIO |
| `DEBOUNCE_MS` | 50 | Hook switch debounce time |
| `QUEUE_BUFFERS` | 53 | AudioRecordQueue buffer count (max for Teensy 4.1) |

---

## Implementation Phases

| Phase | Goal | Status |
|---|---|---|
| P1 | PlatformIO project init, toolchain verified | ✅ done |
| P2 | `platformio.ini` with Audio + SD lib_deps | ⬜ |
| P3 | `config.h` pin definitions | ⬜ |
| P4 | Hook switch debounce — Serial output on lift/hang | ⬜ |
| P5 | I2S capture — verify audio queue is filling | ⬜ |
| P6 | SD write — save raw PCM, confirm file on card | ⬜ |
| P7 | WAV header — open in Audacity, confirm intelligible audio | ⬜ |
| P8 | File auto-numbering on boot | ⬜ |
| P9 | Power test on LiPo, measure current draw | ⬜ |
| P10 | Fit into phone chassis, final integration | ⬜ |

---

## Libraries

```ini
lib_deps =
    https://github.com/PaulStoffregen/Audio
    SD
```

- **Teensy Audio Library** — `AudioInputI2S`, `AudioRecordQueue`, `AudioConnection`
- **SD** — bundled with Teensy framework; uses built-in SD slot (BUILTIN_SDCARD)

---

## Coding Conventions
- Language: C++17, Arduino framework
- All pin and tuning constants defined in `include/config.h`, never magic numbers in `src/main.cpp`
- No dynamic memory allocation (`new`/`malloc`) in the audio loop
- Hook switch must be debounced in software; do not rely on hardware debounce
- WAV header written as raw bytes (no struct padding assumptions)
- SD writes must happen outside ISR context (all in `loop()`)

---

## Known Gotchas
- INMP441 L/R pin **must** be tied to GND (selects left channel); right channel will be silent
- MT3608 output: set to 5V **before** connecting to Teensy VIN — overvoltage will damage the board
- WAV size fields at byte offsets 4 and 40 must be patched after recording stops
- SD card speed matters: use Class 10 or UHS-I; slow cards cause audio dropouts at 44100 Hz
- `AudioRecordQueue` must be started before recording and stopped after — call `.end()` and drain remaining blocks on stop
- USB type in `build_flags` must be set for Serial debug to work over USB
