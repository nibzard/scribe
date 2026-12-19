#include "storage_manager.h"
#include <esp_log.h>
#include <esp_vfs_fat.h>
#include <diskio_impl.h>
#include <diskio_sdmmc.h>
#include <ff.h>
#include <sdmmc_cmd.h>
#include <sys/stat.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <unistd.h>
#if CONFIG_SCRIBE_WOKWI_SIM
#include <driver/spi_master.h>
#include <driver/spi_common.h>
#else
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#endif

static const char* TAG = "SCRIBE_STORAGE";

namespace {

constexpr char kSdcardPath[] = "/sdcard";
constexpr size_t kMaxOpenFiles = 8;
constexpr size_t kAllocationUnitSize = 16 * 1024;
constexpr size_t kFormatWorkBufferSize = 4096;

}  // namespace

StorageManager& StorageManager::getInstance() {
    static StorageManager instance;
    return instance;
}

esp_err_t StorageManager::init() {
    esp_log_level_set(TAG, ESP_LOG_INFO);

    ESP_LOGI(TAG, "Initializing SD card...");
    return mountCard();
}

esp_err_t StorageManager::createDirectories() {
    const char* dirs[] = {
        SCRIBE_BASE_PATH,
        SCRIBE_PROJECTS_DIR,
        SCRIBE_ARCHIVE_DIR,
        SCRIBE_LOGS_DIR,
        SCRIBE_EXPORTS_DIR,
        nullptr
    };

    for (int i = 0; dirs[i] != nullptr; i++) {
        struct stat st;
        if (stat(dirs[i], &st) == 0) {
            if (!S_ISDIR(st.st_mode)) {
                ESP_LOGE(TAG, "Path exists but is not a directory: %s", dirs[i]);
                return ESP_FAIL;
            }
            continue;
        }

        if (errno != ENOENT) {
            ESP_LOGE(TAG, "Failed to stat directory %s: %s", dirs[i], strerror(errno));
            return ESP_FAIL;
        }

        if (mkdir(dirs[i], 0755) != 0 && errno != EEXIST) {
            ESP_LOGE(TAG, "Failed to create directory %s: %s", dirs[i], strerror(errno));
            return ESP_FAIL;
        }
        ESP_LOGI(TAG, "Created directory: %s", dirs[i]);
    }

    return ESP_OK;
}

esp_err_t StorageManager::ensureDirectories() {
    // The function does not check `suspended_`: the format of a card runs while the storage
    // is suspended, and the verification after the format calls this function.
    if (!mounted_) {
        ESP_LOGE(TAG, "SD card not mounted; cannot ensure directories");
        return ESP_ERR_INVALID_STATE;
    }
    return createDirectories();
}

// Initialize the host and probe the card. The steps are the steps of
// `esp_vfs_fat_sdmmc_mount` in ESP-IDF, without the file system.
esp_err_t StorageManager::initCard() {
    if (card_ready_) {
        return ESP_OK;
    }

    if (!card_) {
        card_ = static_cast<sdmmc_card_t*>(malloc(sizeof(sdmmc_card_t)));
        if (!card_) {
            return ESP_ERR_NO_MEM;
        }
    }

    esp_err_t ret = ESP_OK;

#if CONFIG_SCRIBE_WOKWI_SIM
    if (!bus_initialized_) {
        spi_bus_config_t bus_cfg = {};
        bus_cfg.mosi_io_num = static_cast<gpio_num_t>(PIN_SD_CMD);
        bus_cfg.miso_io_num = static_cast<gpio_num_t>(PIN_SD_D0);
        bus_cfg.sclk_io_num = static_cast<gpio_num_t>(PIN_SD_CLK);
        bus_cfg.quadwp_io_num = GPIO_NUM_NC;
        bus_cfg.quadhd_io_num = GPIO_NUM_NC;
        bus_cfg.max_transfer_sz = 16 * 1024;

        ret = spi_bus_initialize(slot_config_.host_id, &bus_cfg, SPI_DMA_CH_AUTO);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to initialize SPI bus: %s", esp_err_to_name(ret));
            return ret;
        }
        bus_initialized_ = true;
    }

    if (device_initialized_) {
        // The last probe of the card failed. Start again from a clean host, as ESP-IDF does.
        sdspi_host_remove_device(device_slot_);
        device_initialized_ = false;
    }

    host_ = SDSPI_HOST_DEFAULT();
    host_.slot = slot_config_.host_id;

    if (host_.init) {
        ret = host_.init();
    }
    if (ret == ESP_OK) {
        ret = sdspi_host_init_device(&slot_config_, &device_slot_);
    }
    if (ret == ESP_OK) {
        device_initialized_ = true;
        host_.slot = device_slot_;
        ret = sdmmc_card_init(&host_, card_);
    }
#else
    if (host_initialized_) {
        // The last probe of the card failed. Start again from a clean host, as ESP-IDF does.
        if (host_.flags & SDMMC_HOST_FLAG_DEINIT_ARG) {
            if (host_.deinit_p) {
                host_.deinit_p(host_.slot);
            }
        } else if (host_.deinit) {
            host_.deinit();
        }
        host_initialized_ = false;
    }

    host_ = SDMMC_HOST_DEFAULT();
    host_.slot = SDMMC_HOST_SLOT_0;
    host_.max_freq_khz = SDMMC_FREQ_HIGHSPEED;

    if (!pwr_ctrl_handle_) {
        sd_pwr_ctrl_ldo_config_t ldo_config = {};
        ldo_config.ldo_chan_id = SDMMC_LDO_CHAN;
        sd_pwr_ctrl_handle_t handle = nullptr;
        ret = sd_pwr_ctrl_new_on_chip_ldo(&ldo_config, &handle);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to init SDMMC LDO: %s", esp_err_to_name(ret));
            return ret;
        }
        pwr_ctrl_handle_ = handle;
    }
    host_.pwr_ctrl_handle = static_cast<sd_pwr_ctrl_handle_t>(pwr_ctrl_handle_);

    sdmmc_slot_config_t slot_config = SDMMC_SLOT_CONFIG_DEFAULT();
    slot_config.width = SDMMC_BUS_WIDTH;
    slot_config.clk = static_cast<gpio_num_t>(PIN_SD_CLK);
    slot_config.cmd = static_cast<gpio_num_t>(PIN_SD_CMD);
    slot_config.d0 = static_cast<gpio_num_t>(PIN_SD_D0);
    slot_config.d1 = static_cast<gpio_num_t>(PIN_SD_D1);
    slot_config.d2 = static_cast<gpio_num_t>(PIN_SD_D2);
    slot_config.d3 = static_cast<gpio_num_t>(PIN_SD_D3);

    if (host_.init) {
        ret = host_.init();
    }
    if (ret == ESP_OK) {
        ret = sdmmc_host_init_slot(host_.slot, &slot_config);
    }
    if (ret == ESP_OK) {
        host_initialized_ = true;
        ret = sdmmc_card_init(&host_, card_);
    }
#endif

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "The SD card is not ready: %s", esp_err_to_name(ret));
        return ret;
    }

    card_ready_ = true;
    sdmmc_card_print_info(stdout, card_);
    return ESP_OK;
}

void StorageManager::releaseFileSystem() {
    if (fat_drive_ == FF_DRV_NOT_USED) {
        return;
    }
    char drv[3] = {static_cast<char>('0' + fat_drive_), ':', 0};
    f_mount(nullptr, drv, 0);
    esp_vfs_fat_unregister_path(kSdcardPath);
    ff_diskio_unregister(fat_drive_);
    fat_drive_ = FF_DRV_NOT_USED;
    fat_fs_ = nullptr;
}

// Mount the file system on the ready card. The steps are the steps of `mount_to_vfs_fat` in
// ESP-IDF.
esp_err_t StorageManager::mountFileSystem(bool format_if_mount_failed) {
    BYTE pdrv = FF_DRV_NOT_USED;
    if (ff_diskio_get_drive(&pdrv) != ESP_OK || pdrv == FF_DRV_NOT_USED) {
        ESP_LOGE(TAG, "FatFS has no free drive number");
        return ESP_ERR_NO_MEM;
    }
    ff_diskio_register_sdmmc(pdrv, card_);
    ff_sdmmc_set_disk_status_check(pdrv, false);

    char drv[3] = {static_cast<char>('0' + pdrv), ':', 0};
    esp_vfs_fat_conf_t conf = {};
    conf.base_path = kSdcardPath;
    conf.fat_drive = drv;
    conf.max_files = kMaxOpenFiles;

    FATFS* fs = nullptr;
    esp_err_t ret = esp_vfs_fat_register_cfg(&conf, &fs);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Cannot register %s: %s", kSdcardPath, esp_err_to_name(ret));
        ff_diskio_unregister(pdrv);
        return ret;
    }
    fat_drive_ = pdrv;
    fat_fs_ = fs;

    FRESULT res = f_mount(fs, drv, 1);
    if (res != FR_OK) {
        ESP_LOGW(TAG, "The file system is not available (%d)", static_cast<int>(res));
        bool format = format_if_mount_failed && (res == FR_NO_FILESYSTEM || res == FR_INT_ERR);
        ret = format ? formatFileSystem() : ESP_FAIL;
        if (ret != ESP_OK) {
            // The card can be missing or changed. Probe it again at the next mount.
            releaseFileSystem();
            card_ready_ = false;
            return ret;
        }
    }

    mounted_ = true;
    ret = createDirectories();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create directories: %s", esp_err_to_name(ret));
        unmount();
        return ret;
    }

    refreshFreeSpace();

    ESP_LOGI(TAG, "SD card mounted at %s", kSdcardPath);
    return ESP_OK;
}

esp_err_t StorageManager::mountCard() {
    if (mounted_) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!card_ready_) {
        esp_err_t ret = initCard();
        if (ret != ESP_OK) {
            return ret;
        }
    }
    return mountFileSystem(false);
}

esp_err_t StorageManager::unmount() {
    if (!mounted_) {
        return ESP_ERR_INVALID_STATE;
    }
    mounted_ = false;

    // `f_mount` with opt = 0 releases the volume. The files are closed, so their data is on
    // the card.
    char drv[3] = {static_cast<char>('0' + fat_drive_), ':', 0};
    FRESULT res = f_mount(nullptr, drv, 0);
    esp_err_t ret = esp_vfs_fat_unregister_path(kSdcardPath);
    ff_diskio_unregister(fat_drive_);
    fat_drive_ = FF_DRV_NOT_USED;
    fat_fs_ = nullptr;

    if (res != FR_OK || ret != ESP_OK) {
        ESP_LOGW(TAG, "The release of the file system reported an error: FatFS %d, %s",
                 static_cast<int>(res), esp_err_to_name(ret));
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "SD card released. The card and its host stay ready");
    return ESP_OK;
}

esp_err_t StorageManager::formatFileSystem() {
    // The volume is not mounted. `fat_drive_` and `fat_fs_` are valid.
    void* workbuf = ff_memalloc(kFormatWorkBufferSize);
    if (!workbuf) {
        return ESP_ERR_NO_MEM;
    }

    // One partition for the complete card, as ESP-IDF creates when it formats a card at a
    // mount.
    LBA_t partition_list[] = {100, 0, 0, 0};
    FRESULT res = f_fdisk(fat_drive_, partition_list, workbuf);
    if (res == FR_OK) {
        size_t sector_size = card_->csd.sector_size;
        size_t unit = kAllocationUnitSize;
        if (unit < sector_size) {
            unit = sector_size;
        }
        if (unit > 128 * sector_size) {
            unit = 128 * sector_size;
        }
        char drv[3] = {static_cast<char>('0' + fat_drive_), ':', 0};
        const MKFS_PARM opt = {(BYTE)FM_ANY, 2, 0, 0, static_cast<DWORD>(unit)};
        res = f_mkfs(drv, &opt, workbuf, kFormatWorkBufferSize);
    }
    ff_memfree(workbuf);

    if (res != FR_OK) {
        ESP_LOGE(TAG, "Cannot format the card (%d)", static_cast<int>(res));
        return ESP_FAIL;
    }

    char drv[3] = {static_cast<char>('0' + fat_drive_), ':', 0};
    res = f_mount(static_cast<FATFS*>(fat_fs_), drv, 1);
    if (res != FR_OK) {
        ESP_LOGE(TAG, "The file system is not available after the format (%d)", static_cast<int>(res));
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t StorageManager::formatCard() {
    if (!mounted_) {
        if (!card_ready_) {
            esp_err_t ret = initCard();
            if (ret != ESP_OK) {
                return ret;
            }
        }
        // The fallback gives a file system to a card without one.
        esp_err_t ret = mountFileSystem(true);
        if (ret != ESP_OK) {
            return ret;
        }
    }

    // Format the mounted card: release the volume, format, and mount again.
    mounted_ = false;
    char drv[3] = {static_cast<char>('0' + fat_drive_), ':', 0};
    f_mount(nullptr, drv, 0);

    esp_err_t ret = formatFileSystem();
    if (ret != ESP_OK) {
        releaseFileSystem();
        card_ready_ = false;
        return ret;
    }

    mounted_ = true;
    ret = createDirectories();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create directories: %s", esp_err_to_name(ret));
        unmount();
        return ret;
    }
    return ESP_OK;
}

void StorageManager::refreshFreeSpace() {
    uint64_t total = 0;
    uint64_t free = 0;
    if (!mounted_ || esp_vfs_fat_info(kSdcardPath, &total, &free) != ESP_OK) {
        return;
    }
    free_space_.store(free > SIZE_MAX ? SIZE_MAX : static_cast<size_t>(free));
    has_free_space_.store(true);
}

esp_err_t StorageManager::verifyCard(std::string* detail) {
    if (!mounted_) {
        if (detail) {
            *detail = "SD card not mounted";
        }
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t ret = ensureDirectories();
    if (ret != ESP_OK) {
        if (detail) {
            *detail = std::string("Failed to create directories: ") + esp_err_to_name(ret);
        }
        return ret;
    }

    return writeReadTest(detail);
}

esp_err_t StorageManager::writeReadTest(std::string* detail) {
    auto makeErrno = [&](const char* context) {
        if (!detail) return;
        char buf[128];
        snprintf(buf, sizeof(buf), "%s: errno %d (%s)", context, errno, strerror(errno));
        *detail = buf;
    };

    std::string path = std::string(SCRIBE_BASE_PATH) + "/.rw_test";
    const char* payload = "SCRIBE_STORAGE_TEST";
    const size_t payload_len = strlen(payload);

    FILE* f = fopen(path.c_str(), "wb");
    if (!f) {
        makeErrno("Write test open failed");
        return ESP_FAIL;
    }

    size_t written = fwrite(payload, 1, payload_len, f);
    if (written != payload_len) {
        makeErrno("Write test write failed");
        fclose(f);
        return ESP_FAIL;
    }

    fflush(f);
    int fd = fileno(f);
    if (fd >= 0) {
        fsync(fd);
    }
    fclose(f);

    f = fopen(path.c_str(), "rb");
    if (!f) {
        makeErrno("Read test open failed");
        unlink(path.c_str());
        return ESP_FAIL;
    }

    char buf[32] = {};
    size_t read_bytes = fread(buf, 1, payload_len, f);
    fclose(f);
    unlink(path.c_str());

    if (read_bytes != payload_len || memcmp(buf, payload, payload_len) != 0) {
        if (detail) {
            *detail = "Read test mismatch";
        }
        return ESP_FAIL;
    }

    return ESP_OK;
}
