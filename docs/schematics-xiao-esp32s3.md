# Seeed Studio XIAO ESP32S3 Sense — Full Audio Guestbook Schematics

Complete wiring for the **Seeed Studio XIAO ESP32S3 Sense** with:
- **PCM5100 I2S DAC** (audio output to handset earpiece)
- **SPH0645 I2S MEMS Microphone** (audio input in handset mouthpiece)
- **Phone Pickup / Hook Switch** (closed-loop switch to `GND` when picked up)
- **Built-in microSD Card** (on the XIAO Sense expansion board — no external wiring needed)

---

## 1. Wiring Diagram

```text
                                 Seeed XIAO ESP32S3 Sense
                                 +----------------------+
  PCM5100 DAC (I2S0 Out)         |                      |         Built-in microSD (Sense board)
  +-------------------+          |                      |         (ALREADY WIRED INTERNALLY — DO NOT USE D8-D10)
  | BCK               |<---------+ D0 (GPIO1)    (5V) 5V+---------> PCM5100 VIN
  | LRCK              |<---------+ D1 (GPIO2)       GND +----+----> PCM5100 GND, SCK, FLT, DEMP, FMT
  | DIN               |<---------+ D2 (GPIO3)       3V3 +-+  +----> SPH0645 GND, SEL
  | XSMT <---+        |          |                        |  +----> Hook Switch Wire 2
  | A3V3 ----+ (jump) |          |                        |
  | LROUT -> Earpiece1|          |                        +-------> SPH0645 3V (3.3V ONLY!)
  | AGND  -> Earpiece2|          |                      |
  +-------------------+          |                      |         SPH0645 MEMS Mic (I2S1 In)
                                 |                      |         +-------------------+
                                 | D3 (GPIO4)           +-------->| BCLK              |
                                 | D4 (GPIO5)           +-------->| LRCL              |
                                 | D5 (GPIO6)           |<--------+ DOUT              |
                                 |                      |         | SEL  -> GND (Left)|
  Phone Hook Switch              |                      |         | 3V   -> 3V3       |
  (closed when picked up)        |                      |         | GND  -> GND       |
  +-------------------+          |                      |         +-------------------+
  | Wire 1            +--------->| D6 (GPIO43)          |
  | Wire 2            +--------->| GND                  |
  +-------------------+          |                      |
                                 | D7 (GPIO44)  (SPARE) |
                                 | D8 (GPIO7)  [SD SCK] |
                                 | D9 (GPIO8)  [SD MISO]|
                                 | D10(GPIO9)  [SD MOSI]|
                                 +----------------------+
```

```mermaid
flowchart LR
    subgraph XIAO["Seeed XIAO ESP32S3 Sense"]
        X_5V["5V"]
        X_3V3["3V3"]
        X_GND["GND"]
        X_D0["D0 / GPIO1 (DAC BCK)"]
        X_D1["D1 / GPIO2 (DAC LRCK)"]
        X_D2["D2 / GPIO3 (DAC DIN)"]
        X_D3["D3 / GPIO4 (MIC BCLK)"]
        X_D4["D4 / GPIO5 (MIC LRCL)"]
        X_D5["D5 / GPIO6 (MIC DOUT)"]
        X_D6["D6 / GPIO43 (HOOK SW)"]
    end

    subgraph DAC["PCM5100 Breakout"]
        D_VIN["VIN"]
        D_GND["GND / SCK / FLT / DEMP / FMT"]
        D_BCK["BCK"]
        D_LRCK["LRCK"]
        D_DIN["DIN"]
        D_XSMT["XSMT"]
        D_A3V3["A3V3"]
        D_LOUT["LROUT"]
        D_AGND["AGND"]
    end

    subgraph MIC["SPH0645 Breakout"]
        M_3V["3V"]
        M_GND["GND / SEL"]
        M_BCLK["BCLK"]
        M_LRCL["LRCL"]
        M_DOUT["DOUT"]
    end

    subgraph SW["Phone Hook Switch"]
        S_1["Wire 1"]
        S_2["Wire 2"]
    end

    subgraph HP["2-Wire Earpiece"]
        H_1["Wire 1"]
        H_2["Wire 2"]
    end

    X_5V --> D_VIN
    X_GND --> D_GND
    X_D0 --> D_BCK
    X_D1 --> D_LRCK
    X_D2 --> D_DIN
    D_A3V3 <--> D_XSMT
    D_LOUT --> H_1
    D_AGND --> H_2

    X_3V3 --> M_3V
    X_GND --> M_GND
    X_D3 --> M_BCLK
    X_D4 --> M_LRCL
    M_DOUT --> X_D5

    X_D6 --- S_1
    S_2 --- X_GND
```

---

## 2. Pin-by-Pin Table

### PCM5100 DAC (Audio Output — I2S0)
| PCM5100 Pin | XIAO ESP32S3 Pin | Notes |
| :--- | :--- | :--- |
| **VIN** | **5V** *(or 3V3)* | Feeds onboard 3.3V LDO. |
| **GND, SCK, FLT, DEMP, FMT** | **GND** | Internal PLL enabled, normal filter, de-emphasis off, standard Philips I2S. |
| **XSMT** | **A3V3** *(short jumper on DAC)* | **Must be HIGH (3.3V)** to unmute. Never connect to 5V. |
| **BCK** | **D0** (`GPIO1`) | I2S0 Bit Clock. |
| **LRCK** | **D1** (`GPIO2`) | I2S0 Word Select. |
| **DIN** | **D2** (`GPIO3`) | I2S0 Serial Audio Data. |
| **LROUT** | **Earpiece Wire 1** | Mono output is duplicated to both `LROUT` and `ROUT`. |
| **AGND** | **Earpiece Wire 2** | Analog ground return. |

### SPH0645 MEMS Microphone (Audio Input — I2S1)
| SPH0645 Pin | XIAO ESP32S3 Pin | Notes |
| :--- | :--- | :--- |
| **3V** | **3V3** | **3.3V ONLY — do NOT connect to 5V!** |
| **GND** | **GND** | Common ground. |
| **SEL** | **GND** | Selects Left I2S channel (matches firmware). |
| **BCLK** | **D3** (`GPIO4`) | I2S1 Bit Clock. |
| **LRCL** | **D4** (`GPIO5`) | I2S1 Word Select. |
| **DOUT** | **D5** (`GPIO6`) | I2S1 Serial Audio Data into ESP32-S3. |

### Phone Pickup / Hook Switch
| Hook Switch | XIAO ESP32S3 Pin | Logic |
| :--- | :--- | :--- |
| **Wire 1** | **D6** (`GPIO43`) | Configured as `INPUT_PULLUP`. |
| **Wire 2** | **GND** | **Closed loop (`LOW`) = Phone Picked Up**; Open (`HIGH`) = Hung Up. |

### Reserved Pins (Do NOT Wire Externally)
- **`D8` (`GPIO7`)**, **`D9` (`GPIO8`)**, **`D10` (`GPIO9`)**, **`GPIO21`**: Used internally by the Sense board's **microSD card slot**.
- **`D7` (`GPIO44`)**: Free / spare pin for future use.
