#include <Arduino.h>
#include <driver/sdspi_host.h>
#include <driver/spi_common.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>

// =============================================================================
// Seeed Studio XIAO ESP32S3 Sense — Full-Disk FAT32 Repartition & Formatter
// =============================================================================
// Repartitions the entire microSD card (removing any old multi-partition layout
// like Raspberry Pi OS bootfs+ext4) into a single full-capacity FAT32 volume.
// =============================================================================

static constexpr gpio_num_t SD_CS_PIN   = GPIO_NUM_21;
static constexpr gpio_num_t SD_SCK_PIN  = GPIO_NUM_7;
static constexpr gpio_num_t SD_MISO_PIN = GPIO_NUM_8;
static constexpr gpio_num_t SD_MOSI_PIN = GPIO_NUM_9;

static constexpr const char* MOUNT_POINT = "/sd";

void setup() {
    Serial.begin(115200);
    uint32_t start = millis();
    while (!Serial && (millis() - start < 4000)) {
        delay(10);
    }
    delay(500);

    Serial.println("\n====================================================");
    Serial.println("  XIAO ESP32S3 Sense - Full-Disk FAT32 Formatter");
    Serial.println("====================================================");

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.max_freq_khz = 16000;

    spi_bus_config_t bus_cfg = {};
    bus_cfg.mosi_io_num     = SD_MOSI_PIN;
    bus_cfg.miso_io_num     = SD_MISO_PIN;
    bus_cfg.sclk_io_num     = SD_SCK_PIN;
    bus_cfg.quadwp_io_num   = -1;
    bus_cfg.quadhd_io_num   = -1;
    bus_cfg.max_transfer_sz = 4096;

    esp_err_t ret = spi_bus_initialize(static_cast<spi_host_device_t>(host.slot), &bus_cfg, SDSPI_DEFAULT_DMA);
    if (ret != ESP_OK) {
        Serial.printf("[ERROR] spi_bus_initialize failed: %s\n", esp_err_to_name(ret));
        return;
    }

    sdspi_device_config_t slot_config = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_config.gpio_cs = SD_CS_PIN;
    slot_config.host_id = static_cast<spi_host_device_t>(host.slot);

    esp_vfs_fat_sdmmc_mount_config_t mount_config = {};
    mount_config.format_if_mount_failed = true;
    mount_config.max_files              = 5;
    mount_config.allocation_unit_size   = 32 * 1024; // 32 KB clusters for 16 GB FAT32

    sdmmc_card_t* card = nullptr;
    Serial.println("Mounting SD card via SDSPI...");
    ret = esp_vfs_fat_sdspi_mount(MOUNT_POINT, &host, &slot_config, &mount_config, &card);
    if (ret != ESP_OK) {
        Serial.printf("[ERROR] Initial mount failed: %s\n", esp_err_to_name(ret));
        spi_bus_free(static_cast<spi_host_device_t>(host.slot));
        return;
    }

    uint64_t cardMB = (static_cast<uint64_t>(card->csd.capacity) * card->csd.sector_size) / (1024ULL * 1024ULL);
    Serial.printf("Detected SD card: %s (%llu MB)\n", card->cid.name, (unsigned long long)cardMB);

    // Zero sector 0 (old MBR) then format entire disk as single FAT32 partition
    Serial.println("Erasing old partition table (MBR sector 0)...");
    static uint8_t zeroSector[512] = {0};
    ret = sdmmc_write_sectors(card, zeroSector, 0, 1);
    if (ret != ESP_OK) {
        Serial.printf("[ERROR] Failed to zero MBR: %s\n", esp_err_to_name(ret));
        esp_vfs_fat_sdcard_unmount(MOUNT_POINT, card);
        spi_bus_free(static_cast<spi_host_device_t>(host.slot));
        return;
    }

    Serial.println("Formatting entire card as single FAT32 partition (32 KB clusters)...");
    Serial.println("This may take 5-20 seconds, please wait...");
    uint32_t t0 = millis();
    ret = esp_vfs_fat_sdcard_format_cfg(MOUNT_POINT, card, &mount_config);
    if (ret != ESP_OK) {
        Serial.printf("[ERROR] Full-disk format failed: %s\n", esp_err_to_name(ret));
        esp_vfs_fat_sdcard_unmount(MOUNT_POINT, card);
        spi_bus_free(static_cast<spi_host_device_t>(host.slot));
        return;
    }

    Serial.printf("Format succeeded in %.1f seconds!\n", (millis() - t0) / 1000.0f);

    uint64_t totalBytes = 0, freeBytes = 0;
    if (esp_vfs_fat_info(MOUNT_POINT, &totalBytes, &freeBytes) == ESP_OK) {
        Serial.printf("New FAT32 Total Space: %llu MB\n", (unsigned long long)(totalBytes / (1024ULL * 1024ULL)));
        Serial.printf("New FAT32 Free  Space: %llu MB\n", (unsigned long long)(freeBytes / (1024ULL * 1024ULL)));
    }

    esp_vfs_fat_sdcard_unmount(MOUNT_POINT, card);
    spi_bus_free(static_cast<spi_host_device_t>(host.slot));
    Serial.println("=== FULL-DISK FAT32 FORMAT COMPLETE ===");
}

void loop() {
    delay(1000);
}
