/*
 * VL53L0X driver — ported from Pololu vl53l0x-arduino library
 * ESP-IDF v6.x I2C master API, pure C
 *
 * Init sequence: DataInit → StaticInit → ReferenceSPADs → TuningSettings →
 *   VHV Cal → Phase Cal → TimingBudget
 */

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "driver/i2c_master.h"
#include "vl53l0x.h"

static const char *TAG = "vl53l0x";
static i2c_master_dev_handle_t dev = NULL;
static uint8_t stop_variable = 0;

/* ================================================================
 * Low-level I2C
 * ================================================================ */
static esp_err_t w(uint8_t reg, uint8_t val) {
    uint8_t b[2] = {reg, val};
    return i2c_master_transmit(dev, b, 2, 100);
}
static esp_err_t r(uint8_t reg, uint8_t *val) {
    return i2c_master_transmit_receive(dev, &reg, 1, val, 1, 100);
}
static esp_err_t wm(uint8_t reg, const uint8_t *data, size_t n) {
    uint8_t buf[128]; buf[0] = reg; memcpy(buf+1, data, n);
    return i2c_master_transmit(dev, buf, n+1, 100);
}
static esp_err_t rm(uint8_t reg, uint8_t *data, size_t n) {
    return i2c_master_transmit_receive(dev, &reg, 1, data, n, 100);
}
static uint8_t rr(uint8_t reg) { uint8_t v; r(reg, &v); return v; }
static uint16_t rr16(uint8_t reg) {
    uint8_t hi, lo; r(reg, &hi); r(reg+1, &lo);
    return ((uint16_t)hi << 8) | lo;
}

/* ================================================================
 * Register definitions
 * ================================================================ */
enum {
    SYSRANGE_START                = 0x00,
    SYSTEM_SEQUENCE_CONFIG        = 0x01,
    SYSTEM_INTERRUPT_CONFIG_GPIO  = 0x0A,
    SYSTEM_INTERRUPT_CLEAR        = 0x0B,
    RESULT_INTERRUPT_STATUS       = 0x13,
    RESULT_RANGE_STATUS           = 0x14,
    MSRC_CONFIG_CONTROL           = 0x60,
    IDENTIFICATION_MODEL_ID       = 0xC0,
    VHV_CONFIG_PAD_SCL_SDA__EXTSUP_HV = 0x89,
    GLOBAL_CONFIG_SPAD_ENABLES_REF_0  = 0xB0,
    GLOBAL_CONFIG_REF_EN_START_SELECT = 0xB6,
    DYNAMIC_SPAD_NUM_REQUESTED_REF_SPAD = 0x4E,
    DYNAMIC_SPAD_REF_EN_START_OFFSET   = 0x4F,
    GPIO_HV_MUX_ACTIVE_HIGH       = 0x84,
};

/* ================================================================
 * SPAD info capture (Pololu getSpadInfo)
 * ================================================================ */
static bool get_spad_info(uint8_t *count, bool *is_aperture)
{
    w(0x80, 0x01); w(0xFF, 0x01); w(0x00, 0x00);
    w(0xFF, 0x06);
    w(0x83, rr(0x83) | 0x04);
    w(0xFF, 0x07); w(0x81, 0x01);
    w(0x80, 0x01); w(0x94, 0x6b); w(0x83, 0x00);

    int to = 1000;
    while (rr(0x83) == 0x00 && to-- > 0) vTaskDelay(pdMS_TO_TICKS(1));
    if (to <= 0) { ESP_LOGE(TAG, "SPAD info timeout"); return false; }

    w(0x83, 0x01);
    uint8_t tmp = rr(0x92);
    *count = tmp & 0x7f;
    *is_aperture = (tmp >> 7) & 0x01;

    w(0x81, 0x00); w(0xFF, 0x06);
    w(0x83, rr(0x83) & ~0x04);
    w(0xFF, 0x01); w(0x00, 0x01);
    w(0xFF, 0x00); w(0x80, 0x00);
    return true;
}

/* ================================================================
 * Calibration helper (Pololu performSingleRefCalibration)
 * ================================================================ */
static bool ref_cal(uint8_t vhv_init_byte)
{
    w(SYSRANGE_START, 0x01 | vhv_init_byte);
    int to = 1000;
    while ((rr(RESULT_INTERRUPT_STATUS) & 0x07) == 0 && to-- > 0)
        vTaskDelay(pdMS_TO_TICKS(1));
    if (to <= 0) { ESP_LOGE(TAG, "Ref cal timeout"); return false; }
    w(SYSTEM_INTERRUPT_CLEAR, 0x01);
    w(SYSRANGE_START, 0x00);
    return true;
}

/* ================================================================
 * Tuning settings load
 * ================================================================ */
static void load_tuning(void)
{
    w(0xFF, 0x01); w(0x00, 0x00); w(0xFF, 0x00);
    w(0x09, 0x00); w(0x10, 0x00); w(0x11, 0x00);
    w(0x24, 0x01); w(0x25, 0xFF); w(0x75, 0x00);
    w(0xFF, 0x01); w(0x4E, 0x2C); w(0x48, 0x00); w(0x30, 0x20);
    w(0xFF, 0x00); w(0x30, 0x09); w(0x54, 0x00); w(0x31, 0x04);
    w(0x32, 0x03); w(0x40, 0x83); w(0x46, 0x25); w(0x60, 0x00);
    w(0x27, 0x00); w(0x50, 0x06); w(0x51, 0x00); w(0x52, 0x96);
    w(0x56, 0x08); w(0x57, 0x30); w(0x61, 0x00); w(0x62, 0x00);
    w(0x64, 0x00); w(0x65, 0x00); w(0x66, 0xA0);
    w(0xFF, 0x01); w(0x22, 0x32); w(0x47, 0x14); w(0x49, 0xFF); w(0x4A, 0x00);
    w(0xFF, 0x00); w(0x7A, 0x0A); w(0x7B, 0x00); w(0x78, 0x21);
    w(0xFF, 0x01); w(0x23, 0x34); w(0x42, 0x00); w(0x44, 0xFF);
    w(0x45, 0x26); w(0x46, 0x05); w(0x40, 0x40); w(0x0E, 0x06);
    w(0x20, 0x1A); w(0x43, 0x40);
    w(0xFF, 0x00); w(0x34, 0x03); w(0x35, 0x44);
    w(0xFF, 0x01); w(0x31, 0x04); w(0x4B, 0x09); w(0x4C, 0x05); w(0x4D, 0x04);
    w(0xFF, 0x00); w(0x44, 0x00); w(0x45, 0x20); w(0x47, 0x08);
    w(0x48, 0x28); w(0x67, 0x00); w(0x70, 0x04); w(0x71, 0x01);
    w(0x72, 0xFE); w(0x76, 0x00); w(0x77, 0x00);
    w(0xFF, 0x01); w(0x0D, 0x01); w(0xFF, 0x00);
    w(0x80, 0x01); w(0x01, 0xF8);
    w(0xFF, 0x01); w(0x8E, 0x01); w(0x00, 0x01);
    w(0xFF, 0x00); w(0x80, 0x00);
}

/* ================================================================
 * Timing Budget (ported from Pololu setMeasurementTimingBudget)
 * ================================================================ */
#define calcMacroPeriod(vcsel) ((((uint32_t)2304 * (vcsel) * 1655) + 500) / 1000)

static uint16_t encode_timeout(uint32_t mclks)
{
    if (!mclks) return 0;
    uint32_t ls = mclks - 1;
    uint16_t ms = 0;
    while ((ls & 0xFFFFFF00) > 0) { ls >>= 1; ms++; }
    return (ms << 8) | (ls & 0xFF);
}

static uint8_t vcsel_period(uint8_t reg)
{
    return (rr(reg) + 1) << 1;
}

static bool set_measurement_timing_budget(uint32_t budget_us)
{
    const uint16_t SOH = 1910, EOH = 960, PROH = 660, FOH = 550;
    uint32_t used = SOH + EOH;

    uint8_t seq = rr(SYSTEM_SEQUENCE_CONFIG);
    uint8_t pre_vc = vcsel_period(0x50);
    uint8_t final_vc = vcsel_period(0x70);

    /* MSRC/TCC/DSS timeouts */
    uint16_t msrc_mclks = 1 + rr(0x46);
    uint32_t msrc_us = ((uint64_t)msrc_mclks * calcMacroPeriod(pre_vc) + 500) / 1000;

    if (seq & 0x10) used += msrc_us + 590;           /* TCC */
    if (seq & 0x08) used += 2 * (msrc_us + 690);     /* DSS */
    else if (seq & 0x01) used += msrc_us + 660;      /* MSRC */

    /* Pre-range */
    uint16_t pre_mclks = ((uint16_t)(rr16(0x51) & 0xFF) << (uint16_t)(rr16(0x51) >> 8)) + 1;
    uint32_t pre_us = ((uint64_t)pre_mclks * calcMacroPeriod(pre_vc) + 500) / 1000;
    if (!(seq & (1 << 5))) used += pre_us + PROH;

    /* Final range */
    used += FOH;
    if (used > budget_us) { ESP_LOGW(TAG, "Budget too small"); return false; }
    uint32_t final_us = budget_us - used;
    uint32_t final_mclks = ((uint64_t)final_us * 1000 + calcMacroPeriod(final_vc)/2) / calcMacroPeriod(final_vc);
    if (!(seq & (1 << 5))) final_mclks += pre_mclks;

    uint16_t enc = encode_timeout(final_mclks);
    w(0x71, enc >> 8);
    w(0x72, enc & 0xFF);

    ESP_LOGI(TAG, "Timing: %lu us → mclks: %lu (0x%04X)", budget_us, final_mclks, enc);
    return true;
}

/* ================================================================
 * Public API
 * ================================================================ */
esp_err_t vl53l0x_register_device(i2c_master_bus_handle_t bus)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = VL53L0X_I2C_ADDR,
        .scl_speed_hz = 400000,
    };
    return i2c_master_bus_add_device(bus, &cfg, &dev);
}

esp_err_t vl53l0x_init(i2c_master_bus_handle_t bus)
{
    vTaskDelay(pdMS_TO_TICKS(2));

    if (rr(IDENTIFICATION_MODEL_ID) != 0xEE) {
        ESP_LOGE(TAG, "Bad model ID: 0x%02x", rr(IDENTIFICATION_MODEL_ID));
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "VL53L0X found (ID=0xEE)");

    /* DataInit — 2.8V I/O mode */
    w(VHV_CONFIG_PAD_SCL_SDA__EXTSUP_HV,
      rr(VHV_CONFIG_PAD_SCL_SDA__EXTSUP_HV) | 0x01);
    w(0x88, 0x00);
    w(0x80, 0x01); w(0xFF, 0x01); w(0x00, 0x00);
    stop_variable = rr(0x91);
    w(0x00, 0x01); w(0xFF, 0x00); w(0x80, 0x00);
    w(MSRC_CONFIG_CONTROL, rr(MSRC_CONFIG_CONTROL) | 0x12);
    w(0x5E, 0x00); w(0x5F, 0x25);
    w(SYSTEM_SEQUENCE_CONFIG, 0xFF);
    ESP_LOGI(TAG, "DataInit done");

    /* StaticInit — SPAD info */
    uint8_t spad_count; bool spad_type_aperture;
    if (!get_spad_info(&spad_count, &spad_type_aperture)) {
        ESP_LOGE(TAG, "SPAD info fail"); return ESP_FAIL;
    }
    ESP_LOGI(TAG, "SPADs: %u, aperture: %d", spad_count, spad_type_aperture);

    /* Set reference SPADs */
    uint8_t ref_spad_map[6];
    rm(GLOBAL_CONFIG_SPAD_ENABLES_REF_0, ref_spad_map, 6);
    w(0xFF, 0x01);
    w(DYNAMIC_SPAD_REF_EN_START_OFFSET, 0x00);
    w(DYNAMIC_SPAD_NUM_REQUESTED_REF_SPAD, 0x2C);
    w(0xFF, 0x00);
    w(GLOBAL_CONFIG_REF_EN_START_SELECT, 0xB4);

    uint8_t first_spad = spad_type_aperture ? 12 : 0;
    uint8_t spads_enabled = 0;
    for (uint8_t i = 0; i < 48; i++) {
        if (i < first_spad || spads_enabled == spad_count)
            ref_spad_map[i / 8] &= ~(1 << (i % 8));
        else if ((ref_spad_map[i / 8] >> (i % 8)) & 0x1)
            spads_enabled++;
    }
    wm(GLOBAL_CONFIG_SPAD_ENABLES_REF_0, ref_spad_map, 6);

    /* Load tuning settings */
    load_tuning();

    /* Configure interrupt */
    w(SYSTEM_INTERRUPT_CONFIG_GPIO, 0x04);
    w(GPIO_HV_MUX_ACTIVE_HIGH, rr(GPIO_HV_MUX_ACTIVE_HIGH) & ~0x10);
    w(SYSTEM_INTERRUPT_CLEAR, 0x01);

    /* Disable MSRC and TCC, set timing budget */
    w(SYSTEM_SEQUENCE_CONFIG, 0xE8);
    w(0xFF, 0x00);
    w(0x44, 0x00); w(0x45, 0x0A);  /* signal rate limit ~0.05 MCPS */
    set_measurement_timing_budget(150000);  /* 150ms → ~2m */

    /* VHV calibration */
    w(SYSTEM_SEQUENCE_CONFIG, 0x01);
    if (!ref_cal(0x40)) { ESP_LOGE(TAG, "VHV cal fail"); return ESP_FAIL; }

    /* Phase calibration */
    w(SYSTEM_SEQUENCE_CONFIG, 0x02);
    if (!ref_cal(0x00)) { ESP_LOGE(TAG, "Phase cal fail"); return ESP_FAIL; }

    w(SYSTEM_SEQUENCE_CONFIG, 0xE8);

    ESP_LOGI(TAG, "=== VL53L0X init complete ===");
    return ESP_OK;
}

esp_err_t vl53l0x_read_range(uint16_t *range_mm)
{
    if (!dev || !range_mm) return ESP_ERR_INVALID_ARG;

    w(0x80, 0x01); w(0xFF, 0x01); w(0x00, 0x00);
    w(0x91, stop_variable);
    w(0x00, 0x01); w(0xFF, 0x00); w(0x80, 0x00);
    w(SYSRANGE_START, 0x01);

    int to = 1000;
    while ((rr(SYSRANGE_START) & 0x01) && to-- > 0)
        vTaskDelay(pdMS_TO_TICKS(1));
    if (to <= 0) { ESP_LOGE(TAG, "Start bit stuck"); return ESP_ERR_TIMEOUT; }

    to = 1500;
    while ((rr(RESULT_INTERRUPT_STATUS) & 0x07) == 0 && to-- > 0)
        vTaskDelay(pdMS_TO_TICKS(1));
    if (to <= 0) { ESP_LOGE(TAG, "Meas timeout"); return ESP_ERR_TIMEOUT; }

    *range_mm = rr16(RESULT_RANGE_STATUS + 10);
    w(SYSTEM_INTERRUPT_CLEAR, 0x01);

    return ESP_OK;
}

i2c_master_dev_handle_t vl53l0x_get_dev_handle(void) { return dev; }
