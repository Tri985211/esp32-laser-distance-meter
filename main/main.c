/*
 * Laser Distance Meter with SSD1306 OLED Display
 * ESP32-C3 + VL53L0X + SSD1306 128x64
 *
 * PINOUT:
 *   SDA = GPIO4
 *   SCL = GPIO5
 *   VL53L0X addr = 0x29
 *   SSD1306 addr = 0x3C
 */

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "nvs_flash.h"
#include "driver/i2c_master.h"
#include "driver/gpio.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "vl53l0x.h"

static const char *TAG = "main";

/* --- Hardware config --- */
#define I2C_PORT            0
#define PIN_SDA             4
#define PIN_SCL             5
#define PIN_XSHUT           6
#define I2C_FREQ_HZ         400000

#define SSD1306_ADDR        0x3C
#define DISPLAY_WIDTH       128
#define DISPLAY_HEIGHT      64

/* --- Framebuffer for SSD1306 (128x64 = 1024 bytes, 1 bit per pixel) --- */
static uint8_t framebuffer[(DISPLAY_WIDTH * DISPLAY_HEIGHT) / 8];

/* OLED panel handle */
static esp_lcd_panel_handle_t panel_handle = NULL;

/* --- Simple 5x7 Font (ASCII 32-127, uppercase-only for compactness) --- */
static const uint8_t font5x7[96][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /* space */
    {0x00,0x00,0x5F,0x00,0x00}, /* ! */
    {0x00,0x07,0x00,0x07,0x00}, /* " */
    {0x14,0x7F,0x14,0x7F,0x14}, /* # */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* $ */
    {0x23,0x13,0x08,0x64,0x62}, /* % */
    {0x36,0x49,0x55,0x22,0x50}, /* & */
    {0x00,0x05,0x03,0x00,0x00}, /* ' */
    {0x00,0x1C,0x22,0x41,0x00}, /* ( */
    {0x00,0x41,0x22,0x1C,0x00}, /* ) */
    {0x08,0x2A,0x1C,0x2A,0x08}, /* * */
    {0x08,0x08,0x3E,0x08,0x08}, /* + */
    {0x00,0x50,0x30,0x00,0x00}, /* , */
    {0x08,0x08,0x08,0x08,0x08}, /* - */
    {0x00,0x60,0x60,0x00,0x00}, /* . */
    {0x20,0x10,0x08,0x04,0x02}, /* / */
    {0x3E,0x51,0x49,0x45,0x3E}, /* 0 */
    {0x00,0x42,0x7F,0x40,0x00}, /* 1 */
    {0x42,0x61,0x51,0x49,0x46}, /* 2 */
    {0x21,0x41,0x45,0x4B,0x31}, /* 3 */
    {0x18,0x14,0x12,0x7F,0x10}, /* 4 */
    {0x27,0x45,0x45,0x45,0x39}, /* 5 */
    {0x3C,0x4A,0x49,0x49,0x30}, /* 6 */
    {0x01,0x71,0x09,0x05,0x03}, /* 7 */
    {0x36,0x49,0x49,0x49,0x36}, /* 8 */
    {0x06,0x49,0x49,0x29,0x1E}, /* 9 */
    {0x00,0x36,0x36,0x00,0x00}, /* : */
    {0x00,0x56,0x36,0x00,0x00}, /* ; */
    {0x00,0x08,0x14,0x22,0x41}, /* < */
    {0x14,0x14,0x14,0x14,0x14}, /* = */
    {0x41,0x22,0x14,0x08,0x00}, /* > */
    {0x02,0x01,0x51,0x09,0x06}, /* ? */
    {0x32,0x49,0x79,0x41,0x3E}, /* @ */
    {0x7E,0x11,0x11,0x11,0x7E}, /* A */
    {0x7F,0x49,0x49,0x49,0x36}, /* B */
    {0x3E,0x41,0x41,0x41,0x22}, /* C */
    {0x7F,0x41,0x41,0x22,0x1C}, /* D */
    {0x7F,0x49,0x49,0x49,0x41}, /* E */
    {0x7F,0x09,0x09,0x01,0x01}, /* F */
    {0x3E,0x41,0x41,0x51,0x32}, /* G */
    {0x7F,0x08,0x08,0x08,0x7F}, /* H */
    {0x00,0x41,0x7F,0x41,0x00}, /* I */
    {0x20,0x40,0x41,0x3F,0x01}, /* J */
    {0x7F,0x08,0x14,0x22,0x41}, /* K */
    {0x7F,0x40,0x40,0x40,0x40}, /* L */
    {0x7F,0x02,0x04,0x02,0x7F}, /* M */
    {0x7F,0x04,0x08,0x10,0x7F}, /* N */
    {0x3E,0x41,0x41,0x41,0x3E}, /* O */
    {0x7F,0x09,0x09,0x09,0x06}, /* P */
    {0x3E,0x41,0x51,0x21,0x5E}, /* Q */
    {0x7F,0x09,0x19,0x29,0x46}, /* R */
    {0x46,0x49,0x49,0x49,0x31}, /* S */
    {0x01,0x01,0x7F,0x01,0x01}, /* T */
    {0x3F,0x40,0x40,0x40,0x3F}, /* U */
    {0x1F,0x20,0x40,0x20,0x1F}, /* V */
    {0x7F,0x20,0x18,0x20,0x7F}, /* W */
    {0x63,0x14,0x08,0x14,0x63}, /* X */
    {0x03,0x04,0x78,0x04,0x03}, /* Y */
    {0x61,0x51,0x49,0x45,0x43}, /* Z */
    {0x00,0x00,0x7F,0x41,0x41}, /* [ */
    {0x02,0x04,0x08,0x10,0x20}, /* \ */
    {0x41,0x41,0x7F,0x00,0x00}, /* ] */
    {0x04,0x02,0x01,0x02,0x04}, /* ^ */
    {0x40,0x40,0x40,0x40,0x40}, /* _ */
    {0x00,0x01,0x02,0x04,0x00}, /* ` */
    {0x20,0x54,0x54,0x54,0x78}, /* a */
    {0x7F,0x48,0x44,0x44,0x38}, /* b */
    {0x38,0x44,0x44,0x44,0x20}, /* c */
    {0x38,0x44,0x44,0x48,0x7F}, /* d */
    {0x38,0x54,0x54,0x54,0x18}, /* e */
    {0x08,0x7E,0x09,0x01,0x02}, /* f */
    {0x08,0x14,0x54,0x54,0x3C}, /* g */
    {0x7F,0x08,0x04,0x04,0x78}, /* h */
    {0x00,0x44,0x7D,0x40,0x00}, /* i */
    {0x20,0x40,0x44,0x3D,0x00}, /* j */
    {0x00,0x7F,0x10,0x28,0x44}, /* k */
    {0x00,0x41,0x7F,0x40,0x00}, /* l */
    {0x7C,0x04,0x18,0x04,0x78}, /* m */
    {0x7C,0x08,0x04,0x04,0x78}, /* n */
    {0x38,0x44,0x44,0x44,0x38}, /* o */
    {0x7C,0x14,0x14,0x14,0x08}, /* p */
    {0x08,0x14,0x14,0x18,0x7C}, /* q */
    {0x7C,0x08,0x04,0x04,0x08}, /* r */
    {0x48,0x54,0x54,0x54,0x20}, /* s */
    {0x04,0x3F,0x44,0x40,0x20}, /* t */
    {0x3C,0x40,0x40,0x20,0x7C}, /* u */
    {0x1C,0x20,0x40,0x20,0x1C}, /* v */
    {0x3C,0x40,0x30,0x40,0x3C}, /* w */
    {0x44,0x28,0x10,0x28,0x44}, /* x */
    {0x0C,0x50,0x50,0x50,0x3C}, /* y */
    {0x44,0x64,0x54,0x4C,0x44}, /* z */
};

/* --- Framebuffer operations --- */
static void fb_clear(void)
{
    memset(framebuffer, 0x00, sizeof(framebuffer));
}

static void fb_set_pixel(int x, int y, bool on)
{
    if (x < 0 || x >= DISPLAY_WIDTH || y < 0 || y >= DISPLAY_HEIGHT) return;
    int byte_idx = x + (y / 8) * DISPLAY_WIDTH;
    int bit_idx = y % 8;
    if (on) {
        framebuffer[byte_idx] |= (1 << bit_idx);
    } else {
        framebuffer[byte_idx] &= ~(1 << bit_idx);
    }
}

static void fb_draw_char(int x, int y, char c, bool on)
{
    if (c < 32 || c > 127) c = '?';
    const uint8_t *glyph = font5x7[c - 32];
    for (int col = 0; col < 5; col++) {
        for (int row = 0; row < 7; row++) {
            if (glyph[col] & (1 << row)) {
                fb_set_pixel(x + col, y + row, on);
            }
        }
    }
}

static void fb_draw_text(int x, int y, const char *text, bool on)
{
    while (*text) {
        fb_draw_char(x, y, *text++, on);
        x += 6; /* 5px char + 1px spacing */
    }
}

static void fb_flush(void)
{
    esp_lcd_panel_draw_bitmap(panel_handle, 0, 0,
                              DISPLAY_WIDTH, DISPLAY_HEIGHT,
                              framebuffer);
}

/* --- OLED initialization --- */
static esp_err_t oled_init(i2c_master_bus_handle_t bus_handle)
{
    esp_err_t ret;

    /* Create I2C panel IO handle */
    esp_lcd_panel_io_i2c_config_t io_config = {
        .dev_addr = SSD1306_ADDR,
        .control_phase_bytes = 1,
        .dc_bit_offset = 6,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .flags = {
            .dc_low_on_data = 0,
            .disable_control_phase = 0,
        },
        .scl_speed_hz = I2C_FREQ_HZ,
    };

    esp_lcd_panel_io_handle_t io_handle = NULL;
    ret = esp_lcd_new_panel_io_i2c(bus_handle, &io_config, &io_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create panel IO: %s", esp_err_to_name(ret));
        return ret;
    }

    /* Create SSD1306 panel */
    esp_lcd_panel_ssd1306_config_t ssd1306_config = {
        .height = DISPLAY_HEIGHT,
        .contrast = 127,
    };

    esp_lcd_panel_dev_config_t panel_config = {
        .bits_per_pixel = 1,
        .reset_gpio_num = -1,
        .flags = {
            .reset_active_high = false,
        },
        .vendor_config = &ssd1306_config,
    };

    ret = esp_lcd_new_panel_ssd1306(io_handle, &panel_config, &panel_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create SSD1306 panel: %s", esp_err_to_name(ret));
        return ret;
    }

    /* Init panel */
    ret = esp_lcd_panel_reset(panel_handle);
    if (ret != ESP_OK) return ret;
    ret = esp_lcd_panel_init(panel_handle);
    if (ret != ESP_OK) return ret;

    /* Turn on display */
    esp_lcd_panel_disp_on_off(panel_handle, true);

    ESP_LOGI(TAG, "SSD1306 OLED initialized @ 0x%02X", SSD1306_ADDR);
    return ESP_OK;
}

/* --- I2C Scanner --- */
static void i2c_scan(i2c_master_bus_handle_t bus_handle)
{
    esp_err_t ret;
    printf("\n");
    printf("     I2C Bus Scanner\n");
    printf("     SDA=GPIO%d  SCL=GPIO%d\n", PIN_SDA, PIN_SCL);
    printf("     0  1  2  3  4  5  6  7  8  9  A  B  C  D  E  F\n");
    printf("   ┌────────────────────────────────────────────────\n");

    for (uint8_t addr = 1; addr < 127; addr++) {
        if (addr % 16 == 1) {
            printf(" %02x │", addr & 0xF0);
        }

        /* Quick probe: try to write nothing to the address */
        ret = i2c_master_probe(bus_handle, addr, 50);
        if (ret == ESP_OK) {
            printf(" %02x", addr);
        } else {
            printf(" --");
        }

        if (addr % 16 == 15) {
            printf("\n");
        }
    }
    printf("\n");
}

void app_main(void)
{
    esp_err_t ret;

    /* Initialize NVS (required for some ESP-IDF subsystems) */
    nvs_flash_init();

    ESP_LOGI(TAG, "=== Laser Distance Meter ===");
    ESP_LOGI(TAG, "SDA=GPIO%d, SCL=GPIO%d, XSHUT=GPIO%d", PIN_SDA, PIN_SCL, PIN_XSHUT);

    /* --- VL53L0X Power-On Sequence via XSHUT --- */
    gpio_config_t xshut_cfg = {
        .pin_bit_mask = (1ULL << PIN_XSHUT),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
    };
    gpio_config(&xshut_cfg);
    gpio_set_level(PIN_XSHUT, 0);
    vTaskDelay(pdMS_TO_TICKS(10));   /* XSHUT LOW for 10ms */
    gpio_set_level(PIN_XSHUT, 1);
    vTaskDelay(pdMS_TO_TICKS(10));   /* Wait for sensor boot (>1.2ms required) */
    ESP_LOGI(TAG, "VL53L0X XSHUT released (GPIO%d HIGH)", PIN_XSHUT);

    /* --- Initialize I2C bus --- */
    i2c_master_bus_config_t i2c_config = {
        .i2c_port = I2C_PORT,
        .sda_io_num = PIN_SDA,
        .scl_io_num = PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags = {
            .enable_internal_pullup = true,
        },
    };

    i2c_master_bus_handle_t bus_handle = NULL;
    ret = i2c_new_master_bus(&i2c_config, &bus_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create I2C bus: %s", esp_err_to_name(ret));
        return;
    }

    /* --- Scan I2C bus --- */
    i2c_scan(bus_handle);

    /* --- Register VL53L0X device --- */
    ret = vl53l0x_register_device(bus_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "VL53L0X device registration failed");
    }

    /* --- Initialize VL53L0X --- */
    ret = vl53l0x_init(bus_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "VL53L0X init failed. Continuing without sensor...");
    }

    /* --- Initialize OLED --- */
    ret = oled_init(bus_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "OLED init failed. No display output.");
        return;
    }

    fb_clear();
    fb_draw_text(0, 0, "Laser Dist Meter", true);
    fb_draw_text(0, 16, "Initializing...", true);
    fb_flush();
    vTaskDelay(pdMS_TO_TICKS(2000));

    /* --- Main loop: read & display --- */
    uint32_t loop_count = 0;

    ESP_LOGI(TAG, "Entering main loop...");

    while (1) {
        fb_clear();

        /* Header */
        fb_draw_text(0, 0, "DISTANCE METER", true);

        /* Separator line */
        for (int x = 0; x < DISPLAY_WIDTH; x++) {
            fb_set_pixel(x, 9, true);
        }

        /* Read distance */
        uint16_t range_mm = 0;
        ret = vl53l0x_read_range(&range_mm);

        if (ret == ESP_OK && range_mm > 0 && range_mm < 2000) {
            /* Large distance number */
            char buf[16];
            if (range_mm >= 1000) {
                snprintf(buf, sizeof(buf), "%u.%03u m", range_mm / 1000, range_mm % 1000);
            } else {
                snprintf(buf, sizeof(buf), "%u mm", range_mm);
            }
            fb_draw_text(0, 16, buf, true);

            /* Bar graph (optional visual) */
            int bar_len = (range_mm * (DISPLAY_WIDTH - 10)) / 2000;
            if (bar_len > DISPLAY_WIDTH - 10) bar_len = DISPLAY_WIDTH - 10;
            if (bar_len < 1) bar_len = 1;
            for (int x = 0; x < bar_len; x++) {
                for (int y = 34; y < 40; y++) {
                    fb_set_pixel(x + 5, y, true);
                }
            }

            /* Status */
            snprintf(buf, sizeof(buf), "Status: OK");
            fb_draw_text(0, 44, buf, true);
        } else {
            /* Error display */
            char err_buf[32];
            snprintf(err_buf, sizeof(err_buf), "No Signal (0x%04X)", range_mm);
            fb_draw_text(0, 16, err_buf, true);
            fb_draw_text(0, 30, "Check sensor", true);
            if (ret != ESP_OK) {
                fb_draw_text(0, 38, esp_err_to_name(ret), true);
            }
            fb_draw_text(0, 52, "(200-2000mm range)", true);
        }

        /* Footer */
        char footer[32];
        snprintf(footer, sizeof(footer), "#%lu", (unsigned long)loop_count);
        fb_draw_text(90, 56, footer, true);

        fb_flush();

        loop_count++;
        vTaskDelay(pdMS_TO_TICKS(200)); /* 5 Hz update rate */
    }
}
