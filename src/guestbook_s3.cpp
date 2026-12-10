#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <SPI.h>
#include <USB.h>
#include <USBMSC.h>
#include <driver/i2s_std.h>
#include <math.h>

// =============================================================================
// Seeed Studio XIAO ESP32S3 Sense — Soviet Telephone Audio Guestbook
// =============================================================================
// Pinout (see docs/schematics-xiao-esp32s3.md):
//   PCM5100 DAC (I2S0 TX):
//     D0 (GPIO1)  -> BCK
//     D1 (GPIO2)  -> LRCK
//     D2 (GPIO3)  -> DIN
//   SPH0645 MEMS Mic (I2S1 RX):
//     D3 (GPIO4)  -> BCLK
//     D4 (GPIO5)  -> LRCL
//     D5 (GPIO6)  -> DOUT  (SEL -> GND)
//   Phone Hook Switch (closed loop to GND when picked up):
//     D6 (GPIO43) -> Hook Switch Wire 1 (INPUT_PULLUP), Wire 2 -> GND
//   Built-in microSD Card (Sense board SPI — DO NOT USE D8/D9/D10):
//     CS=GPIO21, SCK=GPIO7 (D8), MISO=GPIO8 (D9), MOSI=GPIO9 (D10)
// =============================================================================

// Pin Definitions
static constexpr gpio_num_t DAC_BCK_PIN   = GPIO_NUM_1;  // D0
static constexpr gpio_num_t DAC_LRCK_PIN  = GPIO_NUM_2;  // D1
static constexpr gpio_num_t DAC_DIN_PIN   = GPIO_NUM_3;  // D2

static constexpr gpio_num_t MIC_BCLK_PIN  = GPIO_NUM_4;  // D3
static constexpr gpio_num_t MIC_LRCL_PIN  = GPIO_NUM_5;  // D4
static constexpr gpio_num_t MIC_DOUT_PIN  = GPIO_NUM_6;  // D5

static constexpr int HOOK_SWITCH_PIN      = 43;          // D6 (LOW = picked up)

static constexpr int SD_CS_PIN            = 21;
static constexpr int SD_SCK_PIN           = 7;           // D8
static constexpr int SD_MISO_PIN          = 8;           // D9
static constexpr int SD_MOSI_PIN          = 9;           // D10

// Folders
static constexpr const char* PLAYBACK_DIR   = "/playback";
static constexpr const char* RECORDINGS_DIR = "/recordings";

// Recording Audio Quality (Studio 48 kHz, 24-bit Mono PCM WAV)
static constexpr uint32_t REC_SAMPLE_RATE    = 48000;
static constexpr uint16_t REC_BITS_PER_SAMPLE = 24;
static constexpr uint16_t REC_NUM_CHANNELS   = 1;

// Playback & Hook Debounce Tuning
static constexpr uint32_t HOOK_DEBOUNCE_MS = 80;
static constexpr float    PLAYBACK_VOLUME  = 1.0f;
static constexpr float    BEEP_FREQ_HZ     = 1000.0f;
static constexpr uint32_t BEEP_DURATION_MS = 350;

// USB Mass Storage
static USBMSC msc;
static SemaphoreHandle_t sdMutex = nullptr;
static volatile bool mscActive   = false;
static uint32_t sdSectorCount    = 0;
static uint16_t sdSectorSize     = 512;

// I2S Handles
static i2s_chan_handle_t tx_handle = nullptr;
static i2s_chan_handle_t rx_handle = nullptr;

// =============================================================================
// Hook Switch Helpers (Debounced, Active-LOW = Picked Up)
// =============================================================================
static bool isPhonePickedUpRaw() {
    return digitalRead(HOOK_SWITCH_PIN) == LOW;
}

static bool waitDebouncedHookState(bool desiredPickedUp) {
    if (isPhonePickedUpRaw() != desiredPickedUp) {
        return false;
    }
    uint32_t start = millis();
    while (millis() - start < HOOK_DEBOUNCE_MS) {
        if (isPhonePickedUpRaw() != desiredPickedUp) {
            return false;
        }
        delay(5);
    }
    return true;
}

// =============================================================================
// USB Mass Storage (MSC) Callbacks
// =============================================================================
static int32_t onMscWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
    if (!mscActive || !sdMutex || offset != 0 || (bufsize % sdSectorSize) != 0) {
        return -1;
    }
    if (xSemaphoreTake(sdMutex, pdMS_TO_TICKS(500)) != pdTRUE) {
        return -1;
    }
    uint32_t sectors = bufsize / sdSectorSize;
    bool ok = true;
    for (uint32_t i = 0; i < sectors; ++i) {
        if (!SD.writeRAW(buffer + (i * sdSectorSize), lba + i)) {
            ok = false;
            break;
        }
    }
    xSemaphoreGive(sdMutex);
    return ok ? static_cast<int32_t>(bufsize) : -1;
}

static int32_t onMscRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
    if (!mscActive || !sdMutex || offset != 0 || (bufsize % sdSectorSize) != 0) {
        return -1;
    }
    if (xSemaphoreTake(sdMutex, pdMS_TO_TICKS(500)) != pdTRUE) {
        return -1;
    }
    uint8_t* out = static_cast<uint8_t*>(buffer);
    uint32_t sectors = bufsize / sdSectorSize;
    bool ok = true;
    for (uint32_t i = 0; i < sectors; ++i) {
        if (!SD.readRAW(out + (i * sdSectorSize), lba + i)) {
            ok = false;
            break;
        }
    }
    xSemaphoreGive(sdMutex);
    return ok ? static_cast<int32_t>(bufsize) : -1;
}

static bool onMscStartStop(uint8_t power_condition, bool start, bool load_eject) {
    Serial.printf("[USB MSC] StartStop: power=%u start=%d eject=%d\n", power_condition, start, load_eject);
    return true;
}

static void detachUsbMscForLocalAccess() {
    if (!mscActive) return;
    Serial.println("[USB MSC] Detaching from host for local audio session...");
    mscActive = false;
    msc.mediaPresent(false);
    delay(150);

    // Remount SD to refresh FatFs caches (picks up any files copied from Mac)
    if (xSemaphoreTake(sdMutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
        SD.end();
        delay(20);
        if (!SD.begin(SD_CS_PIN, SPI, 20000000)) {
            SD.begin(SD_CS_PIN, SPI, 4000000);
        }
        xSemaphoreGive(sdMutex);
    }
}

static void attachUsbMscForHostAccess() {
    if (mscActive || sdSectorCount == 0) return;
    Serial.println("[USB MSC] Re-attaching SD card to USB host...");
    if (xSemaphoreTake(sdMutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
        mscActive = true;
        msc.mediaPresent(true);
        xSemaphoreGive(sdMutex);
    }
}

// =============================================================================
// I2S0 TX (PCM5100 DAC) Helpers
// =============================================================================
static bool startDacI2S(uint32_t sampleRateHz) {
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.auto_clear = true;
    if (i2s_new_channel(&chan_cfg, &tx_handle, nullptr) != ESP_OK) {
        Serial.println("[DAC] Failed to allocate I2S0 TX channel");
        return false;
    }

    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(sampleRateHz),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED, // PCM5100 internal PLL (SCK tied to GND)
            .bclk = DAC_BCK_PIN,
            .ws   = DAC_LRCK_PIN,
            .dout = DAC_DIN_PIN,
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = {false, false, false},
        },
    };

    if (i2s_channel_init_std_mode(tx_handle, &std_cfg) != ESP_OK ||
        i2s_channel_enable(tx_handle) != ESP_OK) {
        Serial.println("[DAC] Failed to init/enable I2S0 TX");
        i2s_del_channel(tx_handle);
        tx_handle = nullptr;
        return false;
    }
    return true;
}

static void stopDacI2S() {
    if (!tx_handle) return;
    i2s_channel_disable(tx_handle);
    i2s_del_channel(tx_handle);
    tx_handle = nullptr;
}

static void playBeep(uint32_t sampleRateHz, float freqHz, uint32_t durationMs) {
    if (!tx_handle) return;
    const uint32_t totalFrames = (sampleRateHz * durationMs) / 1000;
    const uint32_t fadeFrames  = sampleRateHz / 100; // 10 ms fade
    const float    amplitude   = 18000.0f;
    const float    phaseStep   = (2.0f * static_cast<float>(M_PI) * freqHz) / static_cast<float>(sampleRateHz);

    int16_t buf[256 * 2];
    float phase = 0.0f;
    uint32_t frame = 0;

    while (frame < totalFrames && isPhonePickedUpRaw()) {
        size_t n = min<size_t>(256, totalFrames - frame);
        for (size_t i = 0; i < n; ++i) {
            float env = 1.0f;
            if (frame < fadeFrames) {
                env = static_cast<float>(frame) / static_cast<float>(fadeFrames);
            } else if (frame > totalFrames - fadeFrames) {
                env = static_cast<float>(totalFrames - frame) / static_cast<float>(fadeFrames);
            }
            int16_t s = static_cast<int16_t>(sinf(phase) * amplitude * env);
            phase += phaseStep;
            if (phase >= 2.0f * static_cast<float>(M_PI)) phase -= 2.0f * static_cast<float>(M_PI);
            buf[i * 2]     = s;
            buf[i * 2 + 1] = s;
            ++frame;
        }
        size_t written = 0;
        i2s_channel_write(tx_handle, buf, n * 4, &written, portMAX_DELAY);
    }
}

// =============================================================================
// WAV Playback from /playback/
// =============================================================================
struct WavInfo {
    uint16_t audioFormat   = 0;
    uint16_t numChannels   = 0;
    uint32_t sampleRate    = 0;
    uint16_t bitsPerSample = 0;
    uint32_t dataOffset    = 0;
    uint32_t dataSize      = 0;
};

static bool parseWavHeader(File& f, WavInfo& info) {
    uint8_t riff[12];
    if (f.read(riff, 12) != 12) return false;
    if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) return false;

    bool gotFmt = false, gotData = false;
    while (f.available() >= 8) {
        uint8_t hdr[8];
        if (f.read(hdr, 8) != 8) break;
        uint32_t chunkSize = hdr[4] | (hdr[5] << 8) | (hdr[6] << 16) | (hdr[7] << 24);

        if (memcmp(hdr, "fmt ", 4) == 0 && chunkSize >= 16) {
            uint8_t fmt[16];
            if (f.read(fmt, 16) != 16) return false;
            info.audioFormat   = fmt[0] | (fmt[1] << 8);
            info.numChannels   = fmt[2] | (fmt[3] << 8);
            info.sampleRate    = fmt[4] | (fmt[5] << 8) | (fmt[6] << 16) | (fmt[7] << 24);
            info.bitsPerSample = fmt[14] | (fmt[15] << 8);
            if (chunkSize > 16) {
                f.seek(f.position() + (chunkSize - 16));
            }
            gotFmt = true;
        } else if (memcmp(hdr, "data", 4) == 0) {
            info.dataOffset = f.position();
            info.dataSize   = chunkSize;
            gotData = true;
            break;
        } else {
            f.seek(f.position() + chunkSize + (chunkSize & 1));
        }
    }

    return gotFmt && gotData && info.audioFormat == 1 &&
           (info.numChannels == 1 || info.numChannels == 2) &&
           (info.bitsPerSample == 16 || info.bitsPerSample == 24) &&
           info.sampleRate >= 8000 && info.sampleRate <= 96000;
}

static String findPlaybackWavFile() {
    File dir = SD.open(PLAYBACK_DIR);
    if (!dir || !dir.isDirectory()) return "";

    String found = "";
    File entry = dir.openNextFile();
    while (entry) {
        if (!entry.isDirectory()) {
            String name = entry.name();
            String lower = name;
            lower.toLowerCase();
            // Skip macOS hidden AppleDouble files (._*)
            if (!name.startsWith(".") && lower.endsWith(".wav")) {
                found = String(PLAYBACK_DIR) + "/" + name;
                entry.close();
                break;
            }
        }
        entry.close();
        entry = dir.openNextFile();
    }
    dir.close();
    return found;
}

// Returns true if playback finished completely while phone remained picked up
static bool playGreetingFromSD() {
    String wavPath = findPlaybackWavFile();
    if (wavPath.isEmpty()) {
        Serial.println("[PLAYBACK] No .wav file found in /playback/ — playing beep only.");
        if (startDacI2S(32000)) {
            playBeep(32000, BEEP_FREQ_HZ, BEEP_DURATION_MS);
            stopDacI2S();
        }
        return isPhonePickedUpRaw();
    }

    File f = SD.open(wavPath, FILE_READ);
    if (!f) {
        Serial.printf("[PLAYBACK] Failed to open %s\n", wavPath.c_str());
        return false;
    }

    WavInfo info;
    if (!parseWavHeader(f, info)) {
        Serial.printf("[PLAYBACK] Unsupported WAV format in %s\n", wavPath.c_str());
        f.close();
        return false;
    }

    // PCM5100 internal PLL (SCK=GND) needs BCK >= ~1 MHz (fs >= 32 kHz at 16-bit stereo)
    uint32_t upsample = 1;
    if (info.sampleRate < 12000)      upsample = 4; // 8 kHz -> 32 kHz
    else if (info.sampleRate < 24000) upsample = 2; // 16 kHz -> 32 kHz, 22.05 kHz -> 44.1 kHz
    const uint32_t outRate = info.sampleRate * upsample;

    Serial.printf("[PLAYBACK] %s (%u Hz, %u-bit, %u ch -> DAC %u Hz, %ux)\n",
                  wavPath.c_str(), info.sampleRate, info.bitsPerSample,
                  info.numChannels, outRate, upsample);

    if (!startDacI2S(outRate)) {
        f.close();
        return false;
    }

    f.seek(info.dataOffset);
    const size_t bytesPerSample = info.bitsPerSample / 8;
    const size_t frameBytes     = bytesPerSample * info.numChannels;
    uint32_t bytesRemaining     = info.dataSize;

    static uint8_t rawBuf[2048];
    static int16_t outBuf[256 * 2];
    size_t outCount = 0;

    int16_t prevL = 0, prevR = 0;
    bool completed = true;

    while (bytesRemaining >= frameBytes) {
        if (!isPhonePickedUpRaw()) {
            Serial.println("[PLAYBACK] Phone hung up — aborting playback.");
            completed = false;
            break;
        }

        size_t toRead = min<size_t>(sizeof(rawBuf) - (sizeof(rawBuf) % frameBytes), bytesRemaining);
        size_t got = f.read(rawBuf, toRead);
        if (got < frameBytes) break;
        bytesRemaining -= got;

        size_t frames = got / frameBytes;
        for (size_t i = 0; i < frames; ++i) {
            const uint8_t* p = rawBuf + i * frameBytes;
            int16_t curL = 0, curR = 0;

            if (info.bitsPerSample == 16) {
                curL = static_cast<int16_t>(p[0] | (p[1] << 8));
                curR = (info.numChannels == 2) ? static_cast<int16_t>(p[2] | (p[3] << 8)) : curL;
            } else { // 24-bit signed little-endian -> top 16 bits
                curL = static_cast<int16_t>(p[1] | (p[2] << 8));
                curR = (info.numChannels == 2) ? static_cast<int16_t>(p[4] | (p[5] << 8)) : curL;
            }

            for (uint32_t u = 0; u < upsample; ++u) {
                int16_t sL = (upsample == 1)
                    ? curL
                    : static_cast<int16_t>(prevL + ((static_cast<int32_t>(curL) - prevL) * static_cast<int32_t>(u + 1)) / static_cast<int32_t>(upsample));
                int16_t sR = (upsample == 1)
                    ? curR
                    : static_cast<int16_t>(prevR + ((static_cast<int32_t>(curR) - prevR) * static_cast<int32_t>(u + 1)) / static_cast<int32_t>(upsample));

                outBuf[outCount * 2]     = static_cast<int16_t>(sL * PLAYBACK_VOLUME);
                outBuf[outCount * 2 + 1] = static_cast<int16_t>(sR * PLAYBACK_VOLUME);
                ++outCount;

                if (outCount == 256) {
                    size_t written = 0;
                    i2s_channel_write(tx_handle, outBuf, outCount * 4, &written, portMAX_DELAY);
                    outCount = 0;
                }
            }
            prevL = curL;
            prevR = curR;
        }
    }

    if (completed && outCount > 0) {
        size_t written = 0;
        i2s_channel_write(tx_handle, outBuf, outCount * 4, &written, portMAX_DELAY);
    }

    f.close();

    if (completed && isPhonePickedUpRaw()) {
        // Short beep signaling recording start
        playBeep(outRate, BEEP_FREQ_HZ, BEEP_DURATION_MS);
    } else {
        completed = false;
    }

    stopDacI2S();
    return completed;
}

// =============================================================================
// I2S1 RX (SPH0645 MEMS Mic) -> 48 kHz / 24-bit Studio WAV Recording
// =============================================================================
static bool startMicI2S() {
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num  = 8;
    chan_cfg.dma_frame_num = 512;
    if (i2s_new_channel(&chan_cfg, nullptr, &rx_handle) != ESP_OK) {
        Serial.println("[MIC] Failed to allocate I2S1 RX channel");
        return false;
    }

    // SPH0645 outputs 24-bit data left-aligned inside 32-bit I2S slots (Left channel when SEL=GND)
    i2s_std_slot_config_t slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO);
    slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;

    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(REC_SAMPLE_RATE),
        .slot_cfg = slot_cfg,
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = MIC_BCLK_PIN,
            .ws   = MIC_LRCL_PIN,
            .dout = I2S_GPIO_UNUSED,
            .din  = MIC_DOUT_PIN,
            .invert_flags = {false, false, false},
        },
    };

    if (i2s_channel_init_std_mode(rx_handle, &std_cfg) != ESP_OK ||
        i2s_channel_enable(rx_handle) != ESP_OK) {
        Serial.println("[MIC] Failed to init/enable I2S1 RX");
        i2s_del_channel(rx_handle);
        rx_handle = nullptr;
        return false;
    }
    return true;
}

static void stopMicI2S() {
    if (!rx_handle) return;
    i2s_channel_disable(rx_handle);
    i2s_del_channel(rx_handle);
    rx_handle = nullptr;
}

static void writeWavHeader(File& f, uint32_t dataSizeBytes) {
    const uint32_t byteRate   = REC_SAMPLE_RATE * REC_NUM_CHANNELS * (REC_BITS_PER_SAMPLE / 8);
    const uint16_t blockAlign = REC_NUM_CHANNELS * (REC_BITS_PER_SAMPLE / 8);
    const uint32_t riffSize   = 36 + dataSizeBytes;

    uint8_t h[44] = {
        'R', 'I', 'F', 'F',
        static_cast<uint8_t>(riffSize & 0xFF),
        static_cast<uint8_t>((riffSize >> 8) & 0xFF),
        static_cast<uint8_t>((riffSize >> 16) & 0xFF),
        static_cast<uint8_t>((riffSize >> 24) & 0xFF),
        'W', 'A', 'V', 'E',
        'f', 'm', 't', ' ',
        16, 0, 0, 0,                                           // PCM chunk size
        1, 0,                                                  // AudioFormat = PCM
        static_cast<uint8_t>(REC_NUM_CHANNELS), 0,
        static_cast<uint8_t>(REC_SAMPLE_RATE & 0xFF),
        static_cast<uint8_t>((REC_SAMPLE_RATE >> 8) & 0xFF),
        static_cast<uint8_t>((REC_SAMPLE_RATE >> 16) & 0xFF),
        static_cast<uint8_t>((REC_SAMPLE_RATE >> 24) & 0xFF),
        static_cast<uint8_t>(byteRate & 0xFF),
        static_cast<uint8_t>((byteRate >> 8) & 0xFF),
        static_cast<uint8_t>((byteRate >> 16) & 0xFF),
        static_cast<uint8_t>((byteRate >> 24) & 0xFF),
        static_cast<uint8_t>(blockAlign & 0xFF),
        static_cast<uint8_t>((blockAlign >> 8) & 0xFF),
        static_cast<uint8_t>(REC_BITS_PER_SAMPLE & 0xFF),
        static_cast<uint8_t>((REC_BITS_PER_SAMPLE >> 8) & 0xFF),
        'd', 'a', 't', 'a',
        static_cast<uint8_t>(dataSizeBytes & 0xFF),
        static_cast<uint8_t>((dataSizeBytes >> 8) & 0xFF),
        static_cast<uint8_t>((dataSizeBytes >> 16) & 0xFF),
        static_cast<uint8_t>((dataSizeBytes >> 24) & 0xFF),
    };

    f.seek(0);
    f.write(h, sizeof(h));
}

static String nextRecordingPath() {
    uint32_t maxIndex = 0;
    File dir = SD.open(RECORDINGS_DIR);
    if (dir && dir.isDirectory()) {
        File entry = dir.openNextFile();
        while (entry) {
            String name = entry.name();
            if (name.startsWith("msg_") && name.endsWith(".wav")) {
                uint32_t idx = name.substring(4, name.length() - 4).toInt();
                if (idx > maxIndex) maxIndex = idx;
            }
            entry.close();
            entry = dir.openNextFile();
        }
        dir.close();
    }

    char path[64];
    snprintf(path, sizeof(path), "%s/msg_%04lu.wav", RECORDINGS_DIR, static_cast<unsigned long>(maxIndex + 1));
    return String(path);
}

static void recordMessageToSD() {
    String recPath = nextRecordingPath();
    File f = SD.open(recPath, FILE_WRITE);
    if (!f) {
        Serial.printf("[REC] Failed to create %s\n", recPath.c_str());
        return;
    }

    // Reserve 44-byte WAV header
    writeWavHeader(f, 0);

    if (!startMicI2S()) {
        f.close();
        SD.remove(recPath);
        return;
    }

    Serial.printf("[REC] Recording 48 kHz / 24-bit WAV -> %s\n", recPath.c_str());

    static int32_t i2sBuf[512];
    static uint8_t sdBuf[16384]; // 16 KB write buffer for smooth SD throughput
    size_t sdBufPos = 0;
    uint32_t totalDataBytes = 0;
    uint32_t tStart = millis();

    // 1st-order DC-blocking high-pass filter (removes SPH0645 DC offset)
    float prevX = 0.0f;
    float prevY = 0.0f;
    constexpr float DC_ALPHA = 0.996f;

    // Discard first ~60 ms while SPH0645 powers up and settles
    for (int warm = 0; warm < 6; ++warm) {
        size_t bytesRead = 0;
        i2s_channel_read(rx_handle, i2sBuf, sizeof(i2sBuf), &bytesRead, pdMS_TO_TICKS(100));
    }

    while (isPhonePickedUpRaw()) {
        size_t bytesRead = 0;
        if (i2s_channel_read(rx_handle, i2sBuf, sizeof(i2sBuf), &bytesRead, pdMS_TO_TICKS(100)) != ESP_OK || bytesRead == 0) {
            continue;
        }

        size_t samples = bytesRead / sizeof(int32_t);
        for (size_t i = 0; i < samples; ++i) {
            // SPH0645 24-bit signed value sits in top 24 bits of 32-bit word
            int32_t raw24 = i2sBuf[i] >> 8;

            // DC-blocking filter
            float x = static_cast<float>(raw24);
            float y = x - prevX + DC_ALPHA * prevY;
            prevX = x;
            prevY = y;

            // Clamp to signed 24-bit range [-8388608, 8388607]
            int32_t out24 = static_cast<int32_t>(y);
            if (out24 >  8388607) out24 =  8388607;
            if (out24 < -8388608) out24 = -8388608;

            // Pack 24-bit signed little-endian
            sdBuf[sdBufPos++] = static_cast<uint8_t>(out24 & 0xFF);
            sdBuf[sdBufPos++] = static_cast<uint8_t>((out24 >> 8) & 0xFF);
            sdBuf[sdBufPos++] = static_cast<uint8_t>((out24 >> 16) & 0xFF);

            if (sdBufPos >= sizeof(sdBuf) - 3) {
                f.write(sdBuf, sdBufPos);
                totalDataBytes += sdBufPos;
                sdBufPos = 0;
            }
        }
    }

    if (sdBufPos > 0) {
        f.write(sdBuf, sdBufPos);
        totalDataBytes += sdBufPos;
    }

    stopMicI2S();

    // Finalize WAV header with actual recorded length
    writeWavHeader(f, totalDataBytes);
    f.flush();
    f.close();

    float durationSec = static_cast<float>(totalDataBytes) / static_cast<float>(REC_SAMPLE_RATE * 3);
    Serial.printf("[REC] Saved %s (%.1f s, %lu bytes, elapsed %lu ms)\n",
                  recPath.c_str(), durationSec,
                  static_cast<unsigned long>(totalDataBytes + 44),
                  static_cast<unsigned long>(millis() - tStart));
}

// =============================================================================
// Setup & Main State Loop
// =============================================================================
void setup() {
    pinMode(HOOK_SWITCH_PIN, INPUT_PULLUP);

    Serial.begin(115200);
    sdMutex = xSemaphoreCreateMutex();

    // Initialize built-in XIAO ESP32S3 Sense microSD card
    SPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);
    if (!SD.begin(SD_CS_PIN, SPI, 20000000)) {
        SD.begin(SD_CS_PIN, SPI, 4000000);
    }

    if (SD.cardType() != CARD_NONE) {
        SD.mkdir(PLAYBACK_DIR);
        SD.mkdir(RECORDINGS_DIR);
        sdSectorCount = SD.numSectors();
        sdSectorSize  = SD.sectorSize();
    }

    // Start TinyUSB Composite: USB Mass Storage (SD Card) + USB CDC Serial (programming & logs)
    if (sdSectorCount > 0) {
        msc.vendorID("SOVIET");
        msc.productID("AUDIO GUESTBOOK");
        msc.productRevision("1.0");
        msc.onRead(onMscRead);
        msc.onWrite(onMscWrite);
        msc.onStartStop(onMscStartStop);
        msc.isWritable(true);
        mscActive = !isPhonePickedUpRaw();
        msc.mediaPresent(mscActive);
        msc.begin(sdSectorCount, sdSectorSize);
    }
    USB.begin();

    delay(1500);
    Serial.println("\n====================================================");
    Serial.println("  Soviet Telephone Audio Guestbook (XIAO ESP32S3)");
    Serial.println("====================================================");
    Serial.printf("SD Card : %llu MB FAT32 (%lu sectors x %u B)\n",
                  (unsigned long long)(SD.totalBytes() / (1024ULL * 1024ULL)),
                  static_cast<unsigned long>(sdSectorCount), sdSectorSize);
    Serial.printf("Hook Sw : D6 (GPIO%d) -> %s\n", HOOK_SWITCH_PIN,
                  isPhonePickedUpRaw() ? "PICKED UP" : "HUNG UP");
    Serial.println("USB Mode: Composite Mass Storage + CDC Serial");
    Serial.println("Ready! Drop a .wav into /playback/ and pick up the handset.");
}

void loop() {
    if (waitDebouncedHookState(true)) {
        Serial.println("\n[HOOK] Handset PICKED UP!");
        detachUsbMscForLocalAccess();

        bool playbackFinished = playGreetingFromSD();
        if (playbackFinished && isPhonePickedUpRaw()) {
            recordMessageToSD();
        }

        // Wait until handset is cleanly hung up before re-exposing USB MSC
        while (isPhonePickedUpRaw()) {
            delay(20);
        }
        delay(HOOK_DEBOUNCE_MS);
        Serial.println("[HOOK] Handset HUNG UP — returning to idle.");
        attachUsbMscForHostAccess();
    }

    delay(20);
}
