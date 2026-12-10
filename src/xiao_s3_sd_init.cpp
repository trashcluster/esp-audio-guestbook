#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <SPI.h>

// =============================================================================
// Seeed Studio XIAO ESP32S3 Sense — microSD Wipe & Storage Verification
// =============================================================================
// Built-in Sense expansion board microSD SPI pins:
//   CS   = GPIO 21 (shared with onboard user LED)
//   SCK  = GPIO 7  (D8)
//   MISO = GPIO 8  (D9)
//   MOSI = GPIO 9  (D10)
// =============================================================================

static constexpr int SD_CS_PIN   = 21;
static constexpr int SD_SCK_PIN  = 7;
static constexpr int SD_MISO_PIN = 8;
static constexpr int SD_MOSI_PIN = 9;

static const char* cardTypeName(uint8_t cardType) {
    switch (cardType) {
        case CARD_MMC:  return "MMC";
        case CARD_SD:   return "SDSC";
        case CARD_SDHC: return "SDHC/SDXC";
        default:        return "UNKNOWN";
    }
}

static void listDir(fs::FS& fs, const char* dirname, uint8_t levels) {
    Serial.printf("Listing: %s\n", dirname);
    File root = fs.open(dirname);
    if (!root || !root.isDirectory()) {
        Serial.printf("  [!] Failed to open directory %s\n", dirname);
        return;
    }

    File file = root.openNextFile();
    if (!file) {
        Serial.println("  (empty)");
    }
    while (file) {
        if (file.isDirectory()) {
            Serial.printf("  [DIR]  %s\n", file.path());
            if (levels > 0) {
                listDir(fs, file.path(), levels - 1);
            }
        } else {
            Serial.printf("  [FILE] %s (%llu bytes)\n", file.path(), (unsigned long long)file.size());
        }
        file = root.openNextFile();
    }
}

static size_t wipeDirectory(fs::FS& fs, const char* dirname) {
    size_t removedCount = 0;
    File root = fs.open(dirname);
    if (!root || !root.isDirectory()) {
        return 0;
    }

    File entry = root.openNextFile();
    while (entry) {
        String path = entry.path();
        bool isDir = entry.isDirectory();
        entry.close();

        if (isDir) {
            removedCount += wipeDirectory(fs, path.c_str());
            if (fs.rmdir(path.c_str())) {
                Serial.printf("  Removed dir : %s\n", path.c_str());
                ++removedCount;
            } else {
                Serial.printf("  [WARN] Could not remove dir: %s\n", path.c_str());
            }
        } else {
            if (fs.remove(path.c_str())) {
                Serial.printf("  Removed file: %s\n", path.c_str());
                ++removedCount;
            } else {
                Serial.printf("  [WARN] Could not remove file: %s\n", path.c_str());
            }
        }

        entry = root.openNextFile();
    }

    root.close();
    return removedCount;
}

static bool runStorageTest() {
    Serial.println("\n--- Initializing Guestbook Folders ---");
    SD.mkdir("/recordings");
    SD.mkdir("/greetings");

    // 1. Text file write + readback test
    const char* metaPath = "/recordings/guestbook_info.txt";
    File f = SD.open(metaPath, FILE_WRITE);
    if (!f) {
        Serial.println("[ERROR] Failed to create /recordings/guestbook_info.txt");
        return false;
    }
    f.println("ESP Audio Guestbook - Seeed XIAO ESP32S3 Sense");
    f.println("Status: SD card wiped and ready for WAV recordings.");
    f.close();

    f = SD.open(metaPath, FILE_READ);
    if (!f) {
        Serial.println("[ERROR] Failed to read back /recordings/guestbook_info.txt");
        return false;
    }
    Serial.println("Readback of /recordings/guestbook_info.txt:");
    while (f.available()) {
        Serial.write(f.read());
    }
    f.close();

    // 2. Binary throughput test (256 KB sequential write + verify)
    const char* benchPath = "/recordings/.speed_test.bin";
    static uint8_t buf[4096];
    for (size_t i = 0; i < sizeof(buf); ++i) {
        buf[i] = static_cast<uint8_t>(i & 0xFF);
    }

    const size_t totalChunks = 64; // 64 * 4 KB = 256 KB
    uint32_t t0 = millis();
    File bf = SD.open(benchPath, FILE_WRITE);
    if (!bf) {
        Serial.println("[ERROR] Failed to open speed test file");
        return false;
    }
    for (size_t c = 0; c < totalChunks; ++c) {
        if (bf.write(buf, sizeof(buf)) != sizeof(buf)) {
            Serial.println("[ERROR] Short write during speed test");
            bf.close();
            return false;
        }
    }
    bf.flush();
    bf.close();
    uint32_t writeMs = max<uint32_t>(1, millis() - t0);
    float writeKBps = (256.0f * 1000.0f) / static_cast<float>(writeMs);

    // Verify readback integrity
    bf = SD.open(benchPath, FILE_READ);
    if (!bf || bf.size() != sizeof(buf) * totalChunks) {
        Serial.println("[ERROR] Readback size mismatch");
        if (bf) bf.close();
        return false;
    }
    static uint8_t verifyBuf[4096];
    for (size_t c = 0; c < totalChunks; ++c) {
        if (bf.read(verifyBuf, sizeof(verifyBuf)) != sizeof(verifyBuf) ||
            memcmp(buf, verifyBuf, sizeof(buf)) != 0) {
            Serial.println("[ERROR] Data verification failed!");
            bf.close();
            return false;
        }
    }
    bf.close();
    SD.remove(benchPath);

    Serial.printf("Write + verify 256 KB OK in %u ms (%.1f KB/s)\n", writeMs, writeKBps);
    return true;
}

void setup() {
    Serial.begin(115200);
    // Wait briefly for USB-CDC host to attach so serial logs are captured
    uint32_t start = millis();
    while (!Serial && (millis() - start < 3000)) {
        delay(10);
    }
    delay(500);

    Serial.println("\n====================================================");
    Serial.println("  XIAO ESP32S3 Sense - SD Card Wipe & Storage Test");
    Serial.println("====================================================");

    SPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);

    if (!SD.begin(SD_CS_PIN, SPI, 20000000)) {
        Serial.println("[WARN] 20 MHz mount failed, retrying at 4 MHz...");
        if (!SD.begin(SD_CS_PIN, SPI, 4000000)) {
            Serial.println("[ERROR] SD Card Mount Failed!");
            Serial.println("Check that the microSD card is fully seated and FAT32 formatted.");
            return;
        }
    }

    uint8_t cardType = SD.cardType();
    if (cardType == CARD_NONE) {
        Serial.println("[ERROR] No microSD card detected.");
        return;
    }

    Serial.printf("Card Type  : %s\n", cardTypeName(cardType));
    Serial.printf("Card Size  : %llu MB\n", (unsigned long long)(SD.cardSize() / (1024ULL * 1024ULL)));
    Serial.printf("FAT32 Space: %llu MB\n", (unsigned long long)(SD.totalBytes() / (1024ULL * 1024ULL)));
    Serial.printf("Used Space : %llu KB\n", (unsigned long long)(SD.usedBytes() / 1024ULL));

    if (runStorageTest()) {
        Serial.println("\n--- SD Card Contents ---");
        listDir(SD, "/", 2);
        Serial.printf("Used After : %llu KB\n", (unsigned long long)(SD.usedBytes() / 1024ULL));
        Serial.println("\n=== SD CARD READY TO STORE DATA ===");
        Serial.println("Serial commands: LS | TEST | WIPE");
    } else {
        Serial.println("\n=== SD CARD STORAGE TEST FAILED ===");
    }
}

void loop() {
    if (Serial.available()) {
        String cmd = Serial.readStringUntil('\n');
        cmd.trim();
        cmd.toUpperCase();
        if (cmd == "LS") {
            listDir(SD, "/", 2);
        } else if (cmd == "TEST") {
            runStorageTest();
        } else if (cmd == "WIPE") {
            Serial.println("\n--- Erasing All Files on SD Card ---");
            size_t removed = wipeDirectory(SD, "/");
            Serial.printf("Wipe complete (%u items removed).\n", static_cast<unsigned>(removed));
        }
    }
    delay(50);
}
