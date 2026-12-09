# ESP Audio Guestbook

An open-source DIY audio guestbook built around an ESP32 microcontroller, an I2S DAC (**PCM5100**), and an I2S MEMS microphone (**SPH0645**), designed to fit inside a vintage telephone handset or standalone enclosure.

## Hardware Architecture

| Component | Target (Final) | Current Test Bench |
| :--- | :--- | :--- |
| **MCU** | ESP32-S3 SuperMini *(2× I2S peripherals)* | **ESP32-C6 SuperMini** *(1× I2S peripheral — DAC test)* |
| **DAC (Output)** | PCM5100 I2S Breakout | PCM5100 I2S Breakout |
| **Microphone (Input)** | SPH0645 I2S MEMS Breakout | *(Deferred until ESP32-S3 arrives)* |
| **Earpiece** | 2-wire handset speaker (no jack) | 2-wire handset speaker (no jack) |

> **Why test DAC-only on the ESP32-C6?**  
> The ESP32-C6 only has **one** I2S peripheral, whereas the ESP32-S3 has **two** independent I2S peripherals (ideal for running the PCM5100 DAC and the SPH0645 microphone simultaneously without clock/format compromises). Testing the PCM5100 + earpiece on the C6 first validates the entire playback chain while waiting for the S3.

## Documentation

- [ESP32-C6 + PCM5100 + 2-Wire Earpiece Schematics](docs/schematics-esp32-c6.md) — Simplest wiring guide to test the headphone output right now.

## Quick Start (ESP32-C6 Soundcard Test)

The test firmware in [`src/main.cpp`](src/main.cpp) uses the modern ESP-IDF 5.x / Arduino-ESP32 Core 3.x I2S driver (`driver/i2s_std.h`) to output a repeating **3-note chime (C5 → E5 → G5) + 440 Hz reference tone** on both Left and Right channels so you can immediately verify your 2-wire earpiece.

### Option A — PlatformIO (Recommended)

1. Install PlatformIO Core (`brew install platformio` or VS Code PlatformIO extension).
2. Connect the **ESP32-C6 SuperMini** via USB-C.
3. Build, upload, and open the serial monitor:
   ```bash
   pio run -e esp32-c6-test -t upload -t monitor
   ```

### Option B — Arduino IDE (Core 3.x)

1. Install **Arduino IDE 2.x** and add the **esp32** board package (v3.x) by Espressif Systems.
2. Select board: **ESP32C6 Dev Module** and enable **USB CDC On Boot: Enabled**.
3. Copy the contents of [`src/main.cpp`](src/main.cpp) into a new sketch and click **Upload**.

## Repository Layout

```text
esp-audio-guestbook/
├── docs/
│   └── schematics-esp32-c6.md   # Wiring diagrams & pin tables for C6 + PCM5100 + earpiece
├── src/
│   └── main.cpp                 # ESP32-C6 I2S DAC test firmware (chime + 440 Hz tone)
├── platformio.ini               # PlatformIO config (esp32-c6-test & esp32-s3-supermini)
└── README.md
```
