#include <Arduino.h>
#include <driver/i2s_std.h>
#include <math.h>

// =============================================================================
// ESP32-C6 SuperMini -> PCM5100 I2S DAC Headphone Output Test
// =============================================================================
// Wiring (see docs/schematics-esp32-c6.md):
//   ESP32-C6 5V    -> PCM5100 VIN
//   ESP32-C6 GND   -> PCM5100 GND, SCK, FLT, DEMP, FMT
//   ESP32-C6 GPIO6 -> PCM5100 BCK
//   ESP32-C6 GPIO5 -> PCM5100 LRCK
//   ESP32-C6 GPIO4 -> PCM5100 DIN
//   PCM5100 A3V3   -> PCM5100 XSMT (MUST be HIGH to unmute!)
//   PCM5100 LROUT  -> Earpiece Wire 1
//   PCM5100 AGND   -> Earpiece Wire 2
// =============================================================================

static constexpr gpio_num_t I2S_BCK_PIN  = GPIO_NUM_6; // Bit Clock (BCK)
static constexpr gpio_num_t I2S_LRCK_PIN = GPIO_NUM_5; // Word Select (LRCK / WS)
static constexpr gpio_num_t I2S_DIN_PIN  = GPIO_NUM_4; // Serial Data (DIN)

static constexpr uint32_t SAMPLE_RATE_HZ = 44100;
static constexpr float    VOLUME_SCALE   = 0.35f; // 0.0 to 1.0 (safe level for direct earpiece)
static constexpr size_t   CHUNK_FRAMES   = 256;

static i2s_chan_handle_t tx_handle = nullptr;

// Plays a smooth sine tone with a short fade-in/fade-out to avoid clicks.
static void playTone(float freqHz, uint32_t durationMs) {
    const uint32_t totalFrames = (SAMPLE_RATE_HZ * durationMs) / 1000;
    const uint32_t fadeFrames  = SAMPLE_RATE_HZ / 100; // 10 ms fade
    const float    amplitude   = 32767.0f * VOLUME_SCALE;
    const float    phaseStep   = (2.0f * static_cast<float>(M_PI) * freqHz) / static_cast<float>(SAMPLE_RATE_HZ);

    int16_t buffer[CHUNK_FRAMES * 2]; // Interleaved Stereo (L, R)
    float phase = 0.0f;
    uint32_t frameIndex = 0;

    while (frameIndex < totalFrames) {
        const size_t framesToWrite = min<size_t>(CHUNK_FRAMES, totalFrames - frameIndex);

        for (size_t i = 0; i < framesToWrite; ++i) {
            float env = 1.0f;
            if (frameIndex < fadeFrames) {
                env = static_cast<float>(frameIndex) / static_cast<float>(fadeFrames);
            } else if (frameIndex > totalFrames - fadeFrames) {
                env = static_cast<float>(totalFrames - frameIndex) / static_cast<float>(fadeFrames);
            }

            int16_t sample = 0;
            if (freqHz > 0.0f) {
                sample = static_cast<int16_t>(sinf(phase) * amplitude * env);
                phase += phaseStep;
                if (phase >= 2.0f * static_cast<float>(M_PI)) {
                    phase -= 2.0f * static_cast<float>(M_PI);
                }
            }

            // Duplicate mono signal to both Left (LROUT) and Right (ROUT)
            buffer[i * 2]     = sample;
            buffer[i * 2 + 1] = sample;
            ++frameIndex;
        }

        size_t bytesWritten = 0;
        i2s_channel_write(tx_handle, buffer, framesToWrite * 2 * sizeof(int16_t), &bytesWritten, portMAX_DELAY);
    }
}

static bool initI2S() {
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    if (i2s_new_channel(&chan_cfg, &tx_handle, nullptr) != ESP_OK) {
        Serial.println("[ERROR] Failed to allocate I2S TX channel");
        return false;
    }

    // Standard Philips I2S (matches PCM5100 with FMT tied to GND)
    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE_HZ),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED, // PCM5100 internal PLL used (SCK tied to GND)
            .bclk = I2S_BCK_PIN,
            .ws   = I2S_LRCK_PIN,
            .dout = I2S_DIN_PIN,
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv   = false,
            },
        },
    };

    if (i2s_channel_init_std_mode(tx_handle, &std_cfg) != ESP_OK) {
        Serial.println("[ERROR] Failed to initialize I2S standard mode");
        return false;
    }

    if (i2s_channel_enable(tx_handle) != ESP_OK) {
        Serial.println("[ERROR] Failed to enable I2S channel");
        return false;
    }

    return true;
}

void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println("\n=== ESP32-C6 SuperMini -> PCM5100 DAC Headphone Test ===");

    if (!initI2S()) {
        Serial.println("Halting due to I2S initialization failure.");
        while (true) {
            delay(1000);
        }
    }

    Serial.println("I2S initialized (44.1 kHz, 16-bit stereo, Philips I2S).");
    Serial.println("Playing test chime (C5 -> E5 -> G5) + 440 Hz tone on loop...");
}

void loop() {
    Serial.println("-> Playing chime: C5 - E5 - G5");
    playTone(523.25f, 250); // C5
    playTone(659.25f, 250); // E5
    playTone(783.99f, 400); // G5
    playTone(0.0f,    300); // Silence

    Serial.println("-> Playing reference tone: 440 Hz (A4)");
    playTone(440.00f, 600); // A4
    playTone(0.0f,   1000); // Pause before repeating
}
