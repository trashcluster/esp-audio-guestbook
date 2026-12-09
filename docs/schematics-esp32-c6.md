# ESP32-C6 SuperMini + PCM5100 + 2-Wire Earpiece Schematics

This is the **simplest possible wiring** to test your PCM5100 I2S DAC breakout board and a 2-wire headphone earpiece (no jack) using an **ESP32-C6 SuperMini**.

---

## 1. Simplest Wiring Diagram

```text
  ESP32-C6 SuperMini                  PCM5100 Breakout                   2-Wire Earpiece
  +----------------+                 +----------------+                 (no jack, 2 wires)
  |                |                 |                |
  |            5V  +---------------->+ VIN            |
  |           GND  +--------+------->+ GND            |
  |                |        +------->+ SCK   (PLL)    |
  |                |        +------->+ FLT   (normal) |
  |                |        +------->+ DEMP  (off)    |
  |                |        +------->+ FMT   (I2S)    |
  |                |                 |                |
  |         GPIO6  +---------------->+ BCK            |
  |         GPIO5  +---------------->+ LRCK           |
  |         GPIO4  +---------------->+ DIN            |
  |                |                 |                |
  |                |   (local jumper)|                |
  |                |        +------->+ XSMT  (unmute) |
  |                |        +------->+ A3V3  (3.3V)   |
  |                |                 |                |
  |                |                 | LROUT (LOUT)  +-----------------> Earpiece Wire 1
  |                |                 | AGND          +-----------------> Earpiece Wire 2
  +----------------+                 +----------------+
```

```mermaid
flowchart LR
    subgraph C6["ESP32-C6 SuperMini"]
        C6_5V["5V"]
        C6_GND["GND"]
        C6_G6["GPIO6 (BCLK)"]
        C6_G5["GPIO5 (LRCK / WS)"]
        C6_G4["GPIO4 (DOUT)"]
    end

    subgraph DAC["PCM5100 Breakout"]
        D_VIN["VIN"]
        D_GND["GND"]
        D_SCK["SCK"]
        D_BCK["BCK"]
        D_LRCK["LRCK"]
        D_DIN["DIN"]
        D_FLT["FLT"]
        D_DEMP["DEMP"]
        D_FMT["FMT"]
        D_XSMT["XSMT"]
        D_A3V3["A3V3"]
        D_LOUT["LROUT (LOUT)"]
        D_AGND["AGND"]
    end

    subgraph HP["2-Wire Earpiece"]
        HP_1["Wire 1"]
        HP_2["Wire 2"]
    end

    C6_5V --> D_VIN
    C6_GND --> D_GND
    C6_GND --> D_SCK
    C6_GND --> D_FLT
    C6_GND --> D_DEMP
    C6_GND --> D_FMT

    C6_G6 --> D_BCK
    C6_G5 --> D_LRCK
    C6_G4 --> D_DIN

    D_A3V3 <--> D_XSMT

    D_LOUT --> HP_1
    D_AGND --> HP_2
```

---

## 2. Complete Pin-by-Pin Table

### Digital & Power (ESP32-C6 → PCM5100)

| PCM5100 Pin | Connect To | Why |
| :--- | :--- | :--- |
| **VIN** | ESP32-C6 **5V** *(or 3V3)* | Feeds the breakout's onboard 3.3V LDO regulator. **5V** gives the LDO clean headroom; 3.3V also works if 5V isn't available. |
| **GND** | ESP32-C6 **GND** | Common ground reference. |
| **BCK** | ESP32-C6 **GPIO6** | I2S Bit Clock. |
| **LRCK** | ESP32-C6 **GPIO5** | I2S Word Select / Left-Right Clock. |
| **DIN** | ESP32-C6 **GPIO4** | I2S Serial Audio Data from ESP32. |
| **SCK** | **GND** | Enables the PCM5100's internal PLL so it generates its own master clock from `BCK` (3-wire I2S mode). |

### Configuration Pins (PCM5100)

> **Important:** Check the underside of your PCM5100 breakout board! Many purple/blue boards have solder-bridge pads (`H1L`–`H4L`) that already tie `FLT`, `DEMP`, `XSMT`, and `FMT`. Wiring them explicitly as below guarantees the right state either way.

| PCM5100 Pin | Connect To | Function |
| :--- | :--- | :--- |
| **XSMT** | **A3V3** *(or ESP32 3V3)* | **Soft Mute — MUST be HIGH (3.3V) to hear audio!** Never connect `XSMT` to 5V. |
| **FMT** | **GND** | LOW = Standard Philips I2S format (matches the test firmware). |
| **FLT** | **GND** | LOW = Normal latency digital filter. |
| **DEMP** | **GND** | LOW = De-emphasis filter OFF. |
| **A3V3** | Jumper to **XSMT** | 3.3V analog regulator output from the DAC board itself (convenient pull-up for `XSMT`). |

### Analog Output (PCM5100 → 2-Wire Headphone Earpiece)

| PCM5100 Pin | Connect To | Notes |
| :--- | :--- | :--- |
| **LROUT** *(LOUT)* | **Earpiece Wire 1** | Left channel audio output. The test firmware sends identical mono audio to both Left and Right channels, so `ROUT` works equally well. |
| **AGND** | **Earpiece Wire 2** | Analog ground return. Polarity does not matter for a single 2-wire earpiece. |
| **ROUT** | *(Leave unconnected)* | Unused for a single mono earpiece. Do **not** short `LROUT` and `ROUT` together directly. |
| **AGND** *(2nd pin)* | *(Leave unconnected)* | Both `AGND` pins are internally connected. |

---

## 3. Notes on Driving a 2-Wire Earpiece Directly

- **No polarity to worry about:** A single 2-wire earpiece (like a telephone handset speaker or single headphone driver) works in either wire orientation.
- **Impedance & Volume:** The PCM5100 is a **line-level DAC** (~2.1 Vrms). Most PCM5100/PCM5102 breakout boards include **470 Ω series resistors** on the `LOUT`/`ROUT` outputs, which safely limit current when driving a 32 Ω–300 Ω earpiece directly. Volume will be moderate—usually comfortable when held directly against your ear (just like a phone handset).
- **If you want it louder later:** Add a tiny headphone amp module (e.g., MAX97220 or PAM8403 for a speaker) between `LROUT`/`AGND` and the earpiece.
- **Avoid strapping pins on ESP32-C6:** `GPIO4`, `GPIO5`, and `GPIO6` were chosen because they are clean, non-strapping GPIOs and do not conflict with the USB-C port (`GPIO12`/`GPIO13`) or the onboard LED/boot button (`GPIO8`/`GPIO9`/`GPIO15`).

---

## 4. Future Component Reference (Not Wired Yet)

When the **ESP32-S3 SuperMini** arrives, you will add the **SPH0645 MEMS Microphone** on a second I2S bus:

| SPH0645 Pin | Future Connection (ESP32-S3) | Function |
| :--- | :--- | :--- |
| **3V** | 3.3V | Power (3.3V only!) |
| **GND** | GND | Ground |
| **SEL** | GND | Channel select (LOW = Left channel, HIGH = Right channel) |
| **BCLK** | I2S1 BCLK GPIO | Bit Clock |
| **LRCL** | I2S1 WS GPIO | Word Select / Left-Right Clock |
| **DOUT** | I2S1 DIN GPIO | Audio Data into ESP32-S3 |
