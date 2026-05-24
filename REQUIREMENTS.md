```
## Wedding Message Recorder — Requirements

### Concept
Transform a vintage rotary phone into a guest message recorder for a wedding. When a guest lifts the handset, recording starts automatically. When they hang up, the recording stops and saves to SD card as a WAV file. Files are downloaded after the wedding by plugging into a laptop.

---

### Hardware

Component | Notes
Teensy 4.1 or ESP32_DevkitC_V4 | Main microcontroller
INMP441 | I2S MEMS microphone, omnidirectional
SD card | Teensy 4.1 built-in SD slot
TP4056 USB-C module | LiPo charger
LiPo battery 3.7V | Main power
MT3608 boost converter | 3.7V to 5V for Teensy
Hook switch - original from the phone | Detects handset lift/hang
Status LED + 220 ohm resistor | Recording indicator
