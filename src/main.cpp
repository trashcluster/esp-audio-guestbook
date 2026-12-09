#include <Arduino.h>
#include <driver/i2s_std.h>
#include "greeting_audio.h"

// =============================================================================
// ESP32-C6 SuperMini -> PCM5100 I2S DAC Voice Test (8 kHz Vintage Telephone)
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

// PCM5100 internal PLL (SCK=GND) needs BCK >= ~1 MHz, so we upsample 8 kHz
// stored audio 4x on the fly to 32 kHz (BCK = 1.024 MHz) with zero extra flash.
static constexpr uint32_t UPSAMPLE_FACTOR    = 4;
static constexpr uint32_t I2S_OUTPUT_RATE_HZ = GREETING_SAMPLE_RATE * UPSAMPLE_FACTOR;

static constexpr float  VOLUME_SCALE = 1.0f; // Full-scale output (compressed audio)
static constexpr size_t CHUNK_FRAMES = 256;

static i2s_chan_handle_t tx_handle = nullptr;

static void playSilence(uint32_t durationMs) {
    const uint32_t totalFrames = (I2S_OUTPUT_RATE_HZ * durationMs) / 1000;
    int16_t zeros[CHUNK_FRAMES * 2] = {0};

    uint32_t writtenFrames = 0;
    while (writtenFrames < totalFrames) {
        const size_t framesToWrite = min<size_t>(CHUNK_FRAMES, totalFrames - writtenFrames);
        size_t bytesWritten = 0;
        i2s_channel_write(tx_handle, zeros, framesToWrite * 2 * sizeof(int16_t), &bytesWritten, portMAX_DELAY);
        writtenFrames += framesToWrite;
    }
}

// Plays mono PCM with linear-interpolated upsampling to I2S_OUTPUT_RATE_HZ
static void playClip(const int16_t* pcmMono, size_t numSamples) {
    int16_t buffer[CHUNK_FRAMES * 2]; // Interleaved Stereo (L, R)
    size_t outCount = 0;

    for (size_t idx = 0; idx < numSamples; ++idx) {
        const int32_t s0 = pcmMono[idx];
        const int32_t s1 = (idx + 1 < numSamples) ? pcmMono[idx + 1] : 0;

        for (uint32_t step = 0; step < UPSAMPLE_FACTOR; ++step) {
            const int32_t interp = s0 + ((s1 - s0) * static_cast<int32_t>(step)) / static_cast<int32_t>(UPSAMPLE_FACTOR);
            const int16_t sample = static_cast<int16_t>(interp * VOLUME_SCALE);

            buffer[outCount * 2]     = sample; // Left (LROUT)
            buffer[outCount * 2 + 1] = sample; // Right (ROUT)
            ++outCount;

            if (outCount == CHUNK_FRAMES) {
                size_t bytesWritten = 0;
                i2s_channel_write(tx_handle, buffer, outCount * 2 * sizeof(int16_t), &bytesWritten, portMAX_DELAY);
                outCount = 0;
            }
        }
    }

    if (outCount > 0) {
        size_t bytesWritten = 0;
        i2s_channel_write(tx_handle, buffer, outCount * 2 * sizeof(int16_t), &bytesWritten, portMAX_DELAY);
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
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(I2S_OUTPUT_RATE_HZ),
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
    Serial.println("\n=== ESP32-C6 SuperMini -> PCM5100 Soviet Telephone Guestbook ===");

    if (!initI2S()) {
        Serial.println("Halting due to I2S initialization failure.");
        while (true) {
            delay(1000);
        }
    }

    Serial.printf(
        "I2S initialized: source %u Hz -> output %u Hz (%ux upsampled, 16-bit stereo).\n",
        GREETING_SAMPLE_RATE,
        I2S_OUTPUT_RATE_HZ,
        UPSAMPLE_FACTOR
    );
    Serial.println("Looping 102s Soviet telephone wedding monologue...");
}

void loop() {
    Serial.println("-> Playing: Soviet telephone 1978 wedding monologue (102.6s @ 8kHz)...");
    playClip(GREETING_PCM, GREETING_NUM_SAMPLES);
    playSilence(2000);
}
