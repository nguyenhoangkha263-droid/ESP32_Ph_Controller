/*
 * Swimming Pool pH Control - TFT 3.2" (ILI9341, 320x240, SPI) + XPT2046 tren ESP32-S3 - ESP-IDF
 *
 * TFT CS   -> GPIO10     TFT RST -> GPIO21     TFT DC -> GPIO14
 * TFT MOSI -> GPIO11     TFT SCK -> GPIO12     TFT MISO -> GPIO13 (dung chung voi touch)
 * TFT LED  -> 3.3V
 * Touch XPT2046 (chung bus SPI): T_CS -> GPIO41, T_IRQ -> GPIO42
 *
 * Actuators (Thiet bi chap hanh - ON = muc cao, OFF = muc thap):
 * - Bom tuan hoan chinh : GPIO15
 * - Bom hoa chat +pH    : GPIO16
 * - Bom hoa chat -pH    : GPIO17
 * - Den xanh            : GPIO18
 * - Den do              : GPIO1
 * - Den vang            : GPIO2
 * - Buzzer              : GPIO7
 *
 * Page 0 (cho) --cham--> Page 1 (menu) --AUTO--> Auto 1..3 / --MANUAL--> Manual 1..3 (BACK / NEXT / HOME)
 * MEASURE pH (Page 1, Auto 1, Manual 1) -> Sensor Setup -> READY -> Timer 01:30 -> cap nhat pH -> quay lai trang truoc do.
 * IDLE_TIMEOUT_MS khong cham -> Page 0 (tru Sensor Setup va Timer). Tai Page 0 hien luan phien 6 trang canh bao.
 * calib = 0: canh bao theo cam bien that. calib = 1: che do debug, luan phien Page 0 (5 s) / Alert 1..6 (5 s).
 */
#include <assert.h>
#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "Auto_PH_Controller.h"
#include "net.h"
#include "sensors.h"
#include "ui_assets.h"
#include "ui_popup.h"
#include "wifi_mgr.h"
#include "net_config.h"

#define PIN_MISO 13
#define PIN_MOSI 11
#define PIN_SCK  12
#define PIN_CS   10
#define PIN_DC   14
#define PIN_RST  21
#define PIN_TCS  41 /* T_CS  */
#define PIN_TIRQ 42 /* T_IRQ (active low) */

/* Chan GPIO thiet bi chap hanh */
#define PIN_ACT_PUMP_CIRC    17 /* Bom tuan hoan chinh (da dao voi +pH) */
#define PIN_ACT_PUMP_INC     16 /* Bom hoa chat +pH (da dao voi bom tuan hoan) */
#define PIN_ACT_PUMP_DEC     15 /* Bom hoa chat -pH */
#define PIN_ACT_BUZZER       7  /* Coi Buzzer */
#define PIN_ACT_LIGHT_RED    2  /* Den do (da dao voi den vang) */
#define PIN_ACT_LIGHT_GREEN  18 /* Den xanh */
#define PIN_ACT_LIGHT_YELLOW 1  /* Den vang (da dao voi den do) */

#define TFT_HOST   SPI2_HOST /* FSPI: GPIO 10/11/12/13 la chan IOMUX mac dinh cua ESP32-S3 */
#define TFT_SPI_HZ (20 * 1000 * 1000)

/* Che do ngang 320x240 */
#define TFT_W 320
#define TFT_H 240

/* MADCTL: 0x28 = ngang, BGR. Neu bi lat/mat guong/sai mau thu: 0x48, 0xE8, 0x88, 0x20... */
#define TFT_MADCTL 0x28

#define CHUNK_LINES 16

/* RGB565 */
#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define C_BLACK   0x0000
#define C_WHITE   0xFFFF
#define C_RED     RGB565(255, 0, 0)
#define C_GREEN   RGB565(0, 255, 0)
#define C_BLUE    RGB565(0, 0, 255)
#define C_YELLOW  RGB565(255, 255, 0)
#define C_CYAN    RGB565(0, 255, 255)
#define C_MAGENTA RGB565(255, 0, 255)

static spi_device_handle_t s_spi;
static uint16_t *s_buf; /* buffer DMA: TFT_W * CHUNK_LINES pixel */

/* pre-callback: dat chan DC theo user (0 = lenh, 1 = du lieu) */
static void IRAM_ATTR tft_pre_cb(spi_transaction_t *t)
{
    gpio_set_level(PIN_DC, (int)(intptr_t)t->user);
}

static void tft_tx(const void *data, size_t len, int dc)
{
    if (len == 0) {
        return;
    }
    spi_transaction_t t = {
        .length = len * 8,
        .tx_buffer = data,
        .user = (void *)(intptr_t)dc,
    };
    ESP_ERROR_CHECK(spi_device_polling_transmit(s_spi, &t));
}

static void tft_cmd(uint8_t cmd)
{
    tft_tx(&cmd, 1, 0);
}

static void tft_cmd_data(uint8_t cmd, const uint8_t *data, size_t len)
{
    tft_cmd(cmd);
    tft_tx(data, len, 1);
}

static void tft_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint8_t d[4];

    d[0] = x0 >> 8; d[1] = x0 & 0xFF; d[2] = x1 >> 8; d[3] = x1 & 0xFF;
    tft_cmd_data(0x2A, d, 4);
    d[0] = y0 >> 8; d[1] = y0 & 0xFF; d[2] = y1 >> 8; d[3] = y1 & 0xFF;
    tft_cmd_data(0x2B, d, 4);
    tft_cmd(0x2C); /* ghi RAM */
}

static void tft_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > TFT_W || y + h > TFT_H) {
        return;
    }
    uint16_t c = (color >> 8) | (color << 8); /* big-endian tren day SPI */
    for (int i = 0; i < w * CHUNK_LINES; i++) {
        s_buf[i] = c;
    }
    tft_set_window(x, y, x + w - 1, y + h - 1);
    int remain = h;
    while (remain > 0) {
        int lines = remain > CHUNK_LINES ? CHUNK_LINES : remain;
        tft_tx(s_buf, (size_t)w * lines * 2, 1);
        remain -= lines;
    }
}

static void tft_fill(uint16_t color)
{
    tft_fill_rect(0, 0, TFT_W, TFT_H, color);
}

static void tft_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << PIN_DC) | (1ULL << PIN_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    spi_bus_config_t bus = {
        .miso_io_num = PIN_MISO,
        .mosi_io_num = PIN_MOSI,
        .sclk_io_num = PIN_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = TFT_W * CHUNK_LINES * 2,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(TFT_HOST, &bus, SPI_DMA_CH_AUTO));

    spi_device_interface_config_t dev = {
        .clock_speed_hz = TFT_SPI_HZ,
        .mode = 0,
        .spics_io_num = PIN_CS,
        .queue_size = 4,
        .pre_cb = tft_pre_cb,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(TFT_HOST, &dev, &s_spi));

    s_buf = heap_caps_malloc(TFT_W * CHUNK_LINES * 2, MALLOC_CAP_DMA);
    assert(s_buf);

    /* Reset cung */
    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(150));

    tft_cmd(0x01); /* Software reset */
    vTaskDelay(pdMS_TO_TICKS(150));

    static const uint8_t pwrb[]   = {0x00, 0xC1, 0x30};
    static const uint8_t pwrseq[] = {0x64, 0x03, 0x12, 0x81};
    static const uint8_t dtca[]   = {0x85, 0x00, 0x78};
    static const uint8_t pwra[]   = {0x39, 0x2C, 0x00, 0x34, 0x02};
    static const uint8_t prc[]    = {0x20};
    static const uint8_t dtcb[]   = {0x00, 0x00};
    static const uint8_t pwr1[]   = {0x23};
    static const uint8_t pwr2[]   = {0x10};
    static const uint8_t vcom1[]  = {0x3E, 0x28};
    static const uint8_t vcom2[]  = {0x86};
    static const uint8_t madctl[] = {TFT_MADCTL};
    static const uint8_t pixfmt[] = {0x55}; /* RGB565 */
    static const uint8_t frmctr[] = {0x00, 0x18};
    static const uint8_t dfunc[]  = {0x08, 0x82, 0x27};
    static const uint8_t gamma3[] = {0x00};
    static const uint8_t gamma[]  = {0x01};
    static const uint8_t gmp[] = {0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1, 0x37, 0x07, 0x10, 0x03, 0x0E, 0x09, 0x00};
    static const uint8_t gmn[] = {0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1, 0x48, 0x08, 0x0F, 0x0C, 0x31, 0x36, 0x0F};

    tft_cmd_data(0xCF, pwrb, sizeof(pwrb));
    tft_cmd_data(0xED, pwrseq, sizeof(pwrseq));
    tft_cmd_data(0xE8, dtca, sizeof(dtca));
    tft_cmd_data(0xCB, pwra, sizeof(pwra));
    tft_cmd_data(0xF7, prc, sizeof(prc));
    tft_cmd_data(0xEA, dtcb, sizeof(dtcb));
    tft_cmd_data(0xC0, pwr1, sizeof(pwr1));
    tft_cmd_data(0xC1, pwr2, sizeof(pwr2));
    tft_cmd_data(0xC5, vcom1, sizeof(vcom1));
    tft_cmd_data(0xC7, vcom2, sizeof(vcom2));
    tft_cmd_data(0x36, madctl, sizeof(madctl));
    tft_cmd_data(0x3A, pixfmt, sizeof(pixfmt));
    tft_cmd_data(0xB1, frmctr, sizeof(frmctr));
    tft_cmd_data(0xB6, dfunc, sizeof(dfunc));
    tft_cmd_data(0xF2, gamma3, sizeof(gamma3));
    tft_cmd_data(0x26, gamma, sizeof(gamma));
    tft_cmd_data(0xE0, gmp, sizeof(gmp));
    tft_cmd_data(0xE1, gmn, sizeof(gmn));

    tft_cmd(0x11); /* Sleep out */
    vTaskDelay(pdMS_TO_TICKS(120));
    tft_cmd(0x29); /* Display on */
    vTaskDelay(pdMS_TO_TICKS(20));
}

/* ======================= Font 5x7 (bit0 = hang tren) ======================= */
typedef struct {
    char ch;
    uint8_t col[5];
} glyph_t;

static const glyph_t s_font[] = {
    {' ', {0x00, 0x00, 0x00, 0x00, 0x00}}, {'-', {0x08, 0x08, 0x08, 0x08, 0x08}},
    {'.', {0x00, 0x60, 0x60, 0x00, 0x00}}, {':', {0x00, 0x36, 0x36, 0x00, 0x00}},
    {'!', {0x00, 0x00, 0x5F, 0x00, 0x00}}, {'*', {0x14, 0x08, 0x3E, 0x08, 0x14}},
    {'/', {0x20, 0x10, 0x08, 0x04, 0x02}}, {'(', {0x00, 0x1C, 0x22, 0x41, 0x00}}, {')', {0x00, 0x41, 0x22, 0x1C, 0x00}},
    {'0', {0x3E, 0x51, 0x49, 0x45, 0x3E}}, {'1', {0x00, 0x42, 0x7F, 0x40, 0x00}},
    {'2', {0x42, 0x61, 0x51, 0x49, 0x46}}, {'3', {0x21, 0x41, 0x45, 0x4B, 0x31}},
    {'4', {0x18, 0x14, 0x12, 0x7F, 0x10}}, {'5', {0x27, 0x45, 0x45, 0x45, 0x39}},
    {'6', {0x3C, 0x4A, 0x49, 0x49, 0x30}}, {'7', {0x01, 0x71, 0x09, 0x05, 0x03}},
    {'8', {0x36, 0x49, 0x49, 0x49, 0x36}}, {'9', {0x06, 0x49, 0x49, 0x29, 0x1E}},
    {'A', {0x7E, 0x11, 0x11, 0x11, 0x7E}}, {'B', {0x7F, 0x49, 0x49, 0x49, 0x36}},
    {'C', {0x3E, 0x41, 0x41, 0x41, 0x22}}, {'D', {0x7F, 0x41, 0x41, 0x22, 0x1C}},
    {'E', {0x7F, 0x49, 0x49, 0x49, 0x41}}, {'F', {0x7F, 0x09, 0x09, 0x09, 0x01}},
    {'G', {0x3E, 0x41, 0x49, 0x49, 0x7A}}, {'H', {0x7F, 0x08, 0x08, 0x08, 0x7F}},
    {'I', {0x00, 0x41, 0x7F, 0x41, 0x00}}, {'J', {0x20, 0x40, 0x41, 0x3F, 0x01}},
    {'K', {0x7F, 0x08, 0x14, 0x22, 0x41}}, {'L', {0x7F, 0x40, 0x40, 0x40, 0x40}},
    {'M', {0x7F, 0x02, 0x0C, 0x02, 0x7F}}, {'N', {0x7F, 0x04, 0x08, 0x10, 0x7F}},
    {'O', {0x3E, 0x41, 0x41, 0x41, 0x3E}}, {'P', {0x7F, 0x09, 0x09, 0x09, 0x06}},
    {'Q', {0x3E, 0x41, 0x51, 0x21, 0x5E}}, {'R', {0x7F, 0x09, 0x19, 0x29, 0x46}},
    {'S', {0x46, 0x49, 0x49, 0x49, 0x31}}, {'T', {0x01, 0x01, 0x7F, 0x01, 0x01}},
    {'U', {0x3F, 0x40, 0x40, 0x40, 0x3F}}, {'V', {0x1F, 0x20, 0x40, 0x20, 0x1F}},
    {'W', {0x3F, 0x40, 0x38, 0x40, 0x3F}}, {'X', {0x63, 0x14, 0x08, 0x14, 0x63}},
    {'Y', {0x07, 0x08, 0x70, 0x08, 0x07}}, {'Z', {0x61, 0x51, 0x49, 0x45, 0x43}},
};

static const uint8_t *font_get(char c)
{
    c = (char)toupper((unsigned char)c);
    for (size_t i = 0; i < sizeof(s_font) / sizeof(s_font[0]); i++) {
        if (s_font[i].ch == c) {
            return s_font[i].col;
        }
    }
    return s_font[0].col;
}

/* Ve 1 ky tu (o 6s x 8s, co nen bg), scale s */
static void tft_draw_char(int x, int y, char ch, int s, uint16_t fg, uint16_t bg)
{
    int w = 6 * s, h = 8 * s;
    if (x < 0 || y < 0 || x + w > TFT_W || y + h > TFT_H) {
        return;
    }
    const uint8_t *g = font_get(ch);
    uint16_t f = (fg >> 8) | (fg << 8);
    uint16_t b = (bg >> 8) | (bg << 8);
    for (int py = 0; py < h; py++) {
        for (int px = 0; px < w; px++) {
            int col = px / s, row = py / s;
            bool on = col < 5 && row < 7 && ((g[col] >> row) & 1);
            s_buf[py * w + px] = on ? f : b;
        }
    }
    tft_set_window(x, y, x + w - 1, y + h - 1);
    tft_tx(s_buf, (size_t)w * h * 2, 1);
}

/* Ve chuoi can giua theo truc x quanh cx */
static void tft_draw_text_center(int cx, int y, const char *str, int s, uint16_t fg, uint16_t bg)
{
    int n = (int)strlen(str);
    int x = cx - (n * 6 * s) / 2;
    for (int i = 0; i < n; i++) {
        tft_draw_char(x + i * 6 * s, y, str[i], s, fg, bg);
    }
}

/* ======================= Touch XPT2046 ======================= */
static spi_device_handle_t s_touch;

/* Cam ung duoc hieu chinh 2 diem, luu vao NVS flash */
#define TOUCH_Z_MIN   100 /* nguong ap luc de coi la dang cham (tranh nhieu RF Wi-Fi) */
#define TOUCH_USE_IRQ 0   /* 1: dung chan T_IRQ de loc nhanh (chi bat khi T_IRQ xuong thap dung khi cham) */
#define TOUCH_DEBUG   0   /* 1: in gia tri tho ra serial moi 500ms de chan doan day noi */
#define CAL_NVS_NS    "touch_cal"

typedef struct {
    bool swap;
    float ox, kx; /* x = (u - ux1) * kx + ox */
    float oy, ky;
    int ux1, vy1;
} touch_cal_t;

static touch_cal_t s_cal;

static bool touch_cal_load(void)
{
    nvs_handle_t h;
    if (nvs_open(CAL_NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t sz = sizeof(s_cal);
    esp_err_t e = nvs_get_blob(h, "cal", &s_cal, &sz);
    nvs_close(h);
    if (e != ESP_OK || sz != sizeof(s_cal)) {
        return false;
    }
    if (fabsf(s_cal.kx) < 0.0001f || fabsf(s_cal.ky) < 0.0001f) {
        return false;
    }
    return true;
}

static void touch_cal_save(void)
{
    nvs_handle_t h;
    if (nvs_open(CAL_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_blob(h, "cal", &s_cal, sizeof(s_cal));
        nvs_commit(h);
        nvs_close(h);
    }
}

static void touch_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << PIN_TIRQ,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    spi_device_interface_config_t dev = {
        .clock_speed_hz = 2 * 1000 * 1000,
        .mode = 0,
        .spics_io_num = PIN_TCS,
        .queue_size = 1,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(TFT_HOST, &dev, &s_touch));
}

static inline bool touch_pressed(void)
{
    return gpio_get_level(PIN_TIRQ) == 0;
}

static int touch_read_ch(uint8_t cmd)
{
    spi_transaction_t t = {
        .flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_USE_RXDATA,
        .length = 24,
        .tx_data = {cmd, 0, 0},
    };
    ESP_ERROR_CHECK(spi_device_polling_transmit(s_touch, &t));
    return (((t.rx_data[1] << 8) | t.rx_data[2]) >> 3) & 0x0FFF;
}

static int median5(int *a)
{
    for (int i = 1; i < 5; i++) {
        int v = a[i], j = i - 1;
        while (j >= 0 && a[j] > v) {
            a[j + 1] = a[j];
            j--;
        }
        a[j + 1] = v;
    }
    return a[2];
}

/* Doc toa do tho; phat hien cham bang ap luc (Z) ket hop kiem tra muc tin hieu */
static bool touch_read_raw(int *rx, int *ry)
{
    if (TOUCH_USE_IRQ && !touch_pressed()) { /* T_IRQ muc cao = khong cham */
        return false;
    }
    touch_read_ch(0xB1); /* bo mau dau */
    int z1 = touch_read_ch(0xB1);
    int z2 = touch_read_ch(0xC1);

    /* Kiem tra ap luc: khi khong cham, z1 rat nho (< 80) va (z1 + 4095 - z2) nho */
    if (z1 < 80 || (z1 + 4095 - z2) < TOUCH_Z_MIN) {
        touch_read_ch(0x00); /* dua chip ve che do nghi, bat PENIRQ */
        return false;
    }

    int xs[5], ys[5];
    touch_read_ch(0xD0); /* bo mau dau */
    for (int i = 0; i < 5; i++) {
        xs[i] = touch_read_ch(0xD0);
        ys[i] = touch_read_ch(0x90);
    }
    touch_read_ch(0x00); /* dua ve che do nghi, giam nhieu SPI */

    *rx = median5(xs);
    *ry = median5(ys);
    return *rx > 100 && *rx < 3950 && *ry > 100 && *ry < 3950;
}

#if TOUCH_DEBUG
static void touch_debug_print(void)
{
    touch_read_ch(0xB1);
    int z1 = touch_read_ch(0xB1);
    int z2 = touch_read_ch(0xC1);
    int x = touch_read_ch(0xD0);
    x = touch_read_ch(0xD0);
    int y = touch_read_ch(0x90);
    y = touch_read_ch(0x90);
    touch_read_ch(0x00);
    //printf("TOUCH irq=%d z1=%d z2=%d x=%d y=%d\n", gpio_get_level(PIN_TIRQ), z1, z2, x, y);
}
#endif

/* Toa do man hinh (pixel); false neu khong cham */
static bool touch_get(int *x, int *y)
{
    int rx, ry;
    if (!touch_read_raw(&rx, &ry)) {
        return false;
    }
    int u = s_cal.swap ? ry : rx;
    int v = s_cal.swap ? rx : ry;
    float fx = (u - s_cal.ux1) * s_cal.kx + s_cal.ox;
    float fy = (v - s_cal.vy1) * s_cal.ky + s_cal.oy;
    *x = fx < 0 ? 0 : (fx > TFT_W - 1 ? TFT_W - 1 : (int)fx);
    *y = fy < 0 ? 0 : (fy > TFT_H - 1 ? TFT_H - 1 : (int)fy);
    return true;
}

static bool touch_wait_raw_timeout(int *rx, int *ry, uint32_t timeout_ms)
{
    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
    for (;;) {
        if (timeout_ms > 0 && (int32_t)(xTaskGetTickCount() - deadline) >= 0) {
            return false;
        }
        while (!touch_read_raw(rx, ry)) {
            if (timeout_ms > 0 && (int32_t)(xTaskGetTickCount() - deadline) >= 0) {
                return false;
            }
            vTaskDelay(pdMS_TO_TICKS(20));
        }
        vTaskDelay(pdMS_TO_TICKS(150)); /* cho tin hieu on dinh */
        if (touch_read_raw(rx, ry)) {
            break;
        }
    }
    int a, b;
    while (touch_read_raw(&a, &b)) { /* cho nha tay */
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    vTaskDelay(pdMS_TO_TICKS(200));
    return true;
}

static void draw_cross(int x, int y, uint16_t c)
{
    tft_fill_rect(x - 10, y - 1, 21, 3, c);
    tft_fill_rect(x - 1, y - 10, 3, 21, c);
}

/* Hieu chinh 2 diem: luu vao NVS flash. Neu da luu thi tu dong bo qua */
static void touch_calibrate(bool force)
{
    if (!force && touch_cal_load()) {
        printf("[TOUCH] Da tai hieu chinh tu NVS (swap=%d, kx=%.4f, ky=%.4f)\n",
               s_cal.swap, s_cal.kx, s_cal.ky);
        return;
    }

    const int X1 = 20, Y1 = 20, X2 = TFT_W - 20, Y2 = TFT_H - 20;
    int r1x, r1y, r2x, r2y;

    tft_fill(C_BLACK);
    tft_draw_text_center(TFT_W / 2, 70, "CALIBRATE TOUCH", 2, C_YELLOW, C_BLACK);
    tft_draw_text_center(TFT_W / 2, 105, "TAP THE CROSS (4s)", 2, C_WHITE, C_BLACK);
    draw_cross(X1, Y1, C_WHITE);
    if (!touch_wait_raw_timeout(&r1x, &r1y, 4000)) {
        printf("[TOUCH] Khong cham, dung thong so mac dinh\n");
        s_cal.swap = false;
        s_cal.ux1 = 300; s_cal.vy1 = 300;
        s_cal.ox = 20; s_cal.oy = 20;
        s_cal.kx = (float)(X2 - X1) / (3800 - 300);
        s_cal.ky = (float)(Y2 - Y1) / (3800 - 300);
        return;
    }

    tft_fill(C_BLACK);
    tft_draw_text_center(TFT_W / 2, 70, "CALIBRATE TOUCH", 2, C_YELLOW, C_BLACK);
    tft_draw_text_center(TFT_W / 2, 105, "TAP THE CROSS", 2, C_WHITE, C_BLACK);
    draw_cross(X2, Y2, C_WHITE);
    if (!touch_wait_raw_timeout(&r2x, &r2y, 4000)) {
        printf("[TOUCH] Bo qua diem 2 (timeout)\n");
        return;
    }

    s_cal.swap = abs(r2x - r1x) < abs(r2y - r1y);
    int u1 = s_cal.swap ? r1y : r1x, u2 = s_cal.swap ? r2y : r2x;
    int v1 = s_cal.swap ? r1x : r1y, v2 = s_cal.swap ? r2x : r2y;
    if (u2 == u1) u2 = u1 + 1;
    if (v2 == v1) v2 = v1 + 1;
    s_cal.ux1 = u1;
    s_cal.vy1 = v1;
    s_cal.ox = X1;
    s_cal.oy = Y1;
    s_cal.kx = (float)(X2 - X1) / (u2 - u1);
    s_cal.ky = (float)(Y2 - Y1) / (v2 - v1);

    touch_cal_save();
    printf("[TOUCH] Hieu chinh hoan tat va da luu vao NVS!\n");
}

/* ======================= UI ======================= */
#define IDLE_TIMEOUT_MS  60000 /* khong cham 1 phut -> ve Page 0 (co the chinh bang s_idle_timeout_ms) */
#define SENSOR_PERIOD_MS 1000  /* chu ky cap nhat gia tri cam bien (1 giay de luu luong va nhiet do muot ma) */
#define FX_MS            120   /* thoi gian sang nut khi nhan */
#define MEASURE_MS       30000 /* thoi gian do pH: 30 giay */
#define HOME_SHOW_MS     5000  /* Page 0 hien 5 s truoc khi sang trang canh bao */
#define ALERT_SHOW_MS    5000  /* moi trang canh bao hien 5 s */
#define ALERT_PH_OFFSET  0.30f /* pH lech hon 0.3 so voi Setpoint (lon hon hoac nho hon 0.3) -> canh bao */
#define ALERT_COUNT      6
#define ALERT_SNOOZE_MS  (5 * 60 * 1000) /* Tat canh bao trong 5 phut (300 giay) khi nhan nut X */

/* calib = 0: canh bao theo gia tri cam bien that.
 * calib = 1: che do debug - luan phien Page 0 (5 s) / Alert 1 (5 s) / Page 0 / Alert 2 ... / Alert 6, roi lap lai. */
static int calib = 0;
static uint32_t s_idle_timeout_ms = IDLE_TIMEOUT_MS;

/* Anh nen RGB565 big-endian + sprite nam trong flash: xem src/ui_images.c, src/ui_data.c
 * (tao boi tools/make_assets.py) */
static const uint8_t *const PAGE_IMG[UI_PAGE_COUNT] = {
    [UI_PAGE_P0] = img_p0,       [UI_PAGE_P1] = img_p1,         [UI_PAGE_AUTO1] = img_auto1,   [UI_PAGE_AUTO2] = img_auto2,
    [UI_PAGE_AUTO3] = img_auto3, [UI_PAGE_MAN1] = img_man1,     [UI_PAGE_MAN2] = img_man2,     [UI_PAGE_MAN3] = img_man3,
    [UI_PAGE_SETUP] = img_setup, [UI_PAGE_TIMER] = img_timer,   [UI_PAGE_ALERT0] = img_alert0, [UI_PAGE_ALERT1] = img_alert1,
    [UI_PAGE_ALERT2] = img_alert2, [UI_PAGE_ALERT3] = img_alert3, [UI_PAGE_ALERT4] = img_alert4, [UI_PAGE_ALERT5] = img_alert5,
};

typedef struct {
    float ph;   /* 0.00 .. 9.99 */
    float temp; /* 0.0 .. 99.9 (do C) */
    float flow; /* 0.0 .. 99.9 (L/min) */
    bool ph_inc_empty;
    bool ph_dec_empty;
    bool balance_empty;
    bool no_flow;
} sensor_t;

static sensor_t s_sensor = {
    .ph = 7.25f,
    .temp = 37.5f,
    .flow = 12.5f,
    .ph_inc_empty = false,
    .ph_dec_empty = false,
    .balance_empty = false,
    .no_flow = true,
};
static int s_page = UI_PAGE_P0;
static bool s_tog[UI_TOG_COUNT];
static char s_shown[UI_FIELD_COUNT][UI_FIELD_CH + 1]; /* chuoi dang hien thi tren man hinh */
static uint8_t s_sw_shown[UI_SW_COUNT];                /* trang thai dang hien cua cac vung 2 trang thai */
static TickType_t s_idle_deadline;
static TickType_t s_sensor_deadline;

/* Do pH: nho trang truoc khi do de quay lai, thoi diem ket thuc, so giay con lai */
static int s_measure_return = UI_PAGE_P1;
static TickType_t s_measure_end;
static int s_timer_sec = MEASURE_MS / 1000;

/* Luan phien Page 0 / trang canh bao */
static TickType_t s_home_deadline;
static int s_home_alert = -1; /* canh bao vua hien gan nhat */
static TickType_t s_alert_snooze_until[ALERT_COUNT] = {0}; /* Thoi diem het han snooze 5 phut cho tung canh bao */

/* Doc du lieu thuc te tu toan bo cam bien da dau noi:
 * - pH: IO4 (ADC)
 * - Hoa chat +pH: IO5 (digital)
 * - Hoa chat -pH: IO6 (digital)
 * - Be can bang: IO36 (digital)
 * - Xung luu luong: IO40 (pulse counter)
 * - Nhiet do DS18B20: IO47 (1-Wire) */
static void sensors_update(void)
{
    sensors_notify_pumps_state(s_tog[UI_TOG_PUMP_CIRC], s_tog[UI_TOG_PUMP_INC], s_tog[UI_TOG_PUMP_DEC]);
    sensor_reading_t r;
    sensors_read(&r);

    s_sensor.ph = r.ph;
    s_sensor.temp = r.temp;
    s_sensor.flow = r.flow;
    s_sensor.ph_inc_empty = r.ph_inc_empty;
    s_sensor.ph_dec_empty = r.ph_dec_empty;
    s_sensor.balance_empty = r.balance_empty;
    s_sensor.no_flow = r.no_flow;

    printf("[SENSORS] pH=%.2f (V_sensor=%.1f mV) | Temp=%.1f C | Flow=%.2f L/min | Can: +pH=%s (%d mV, IO5), -pH=%s (%d mV, IO6), Be=%s (%d mV, IO8/IO36=%d)\n",
           r.ph, r.ph_sensor_mv, r.temp, r.flow,
           r.ph_inc_empty ? "CAN" : "OK", r.ph_inc_mv,
           r.ph_dec_empty ? "CAN" : "OK", r.ph_dec_mv,
           r.balance_empty ? "CAN" : "OK", r.balance_mv, gpio_get_level((gpio_num_t)PIN_SENSOR_BALANCE_ALT));
    fflush(stdout);
}

/* ======================= Dieu khien Thiet bi Chap hanh ======================= */
static const gpio_num_t s_actuator_pins[UI_TOG_COUNT] = {
    [UI_TOG_PUMP_CIRC]    = (gpio_num_t)PIN_ACT_PUMP_CIRC,
    [UI_TOG_PUMP_INC]     = (gpio_num_t)PIN_ACT_PUMP_INC,
    [UI_TOG_PUMP_DEC]     = (gpio_num_t)PIN_ACT_PUMP_DEC,
    [UI_TOG_BUZZER]       = (gpio_num_t)PIN_ACT_BUZZER,
    [UI_TOG_LIGHT_RED]    = (gpio_num_t)PIN_ACT_LIGHT_RED,
    [UI_TOG_LIGHT_GREEN]  = (gpio_num_t)PIN_ACT_LIGHT_GREEN,
    [UI_TOG_LIGHT_YELLOW] = (gpio_num_t)PIN_ACT_LIGHT_YELLOW,
};

static const char *const s_actuator_names[UI_TOG_COUNT] = {
    [UI_TOG_PUMP_CIRC]    = "Bom tuan hoan chinh (IO15)",
    [UI_TOG_PUMP_INC]     = "Bom hoa chat +pH (IO16)",
    [UI_TOG_PUMP_DEC]     = "Bom hoa chat -pH (IO17)",
    [UI_TOG_BUZZER]       = "Buzzer (IO7)",
    [UI_TOG_LIGHT_RED]    = "Den do (IO1)",
    [UI_TOG_LIGHT_GREEN]  = "Den xanh (IO18)",
    [UI_TOG_LIGHT_YELLOW] = "Den vang (IO2)",
};

/* Thiet bi chap hanh (bom / coi / den): dieu khien GPIO (ON = muc cao 1, OFF = muc thap 0) */
static void actuator_set(int id, bool on)
{
    if (id < 0 || id >= UI_TOG_COUNT) {
        return;
    }
    gpio_num_t pin = s_actuator_pins[id];
    gpio_set_level(pin, on ? 1 : 0);
    printf("[IO] %s -> %s (Muc %d)\n", s_actuator_names[id], on ? "ON" : "OFF", on ? 1 : 0);
    fflush(stdout);
}

static void actuators_init(void)
{
    uint64_t pin_mask = 0;
    for (int i = 0; i < UI_TOG_COUNT; i++) {
        gpio_reset_pin(s_actuator_pins[i]);
        pin_mask |= (1ULL << s_actuator_pins[i]);
    }

    gpio_config_t io_conf = {
        .pin_bit_mask = pin_mask,
        .mode = GPIO_MODE_OUTPUT,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io_conf));

    /* Ban dau luon cho tat ca cac chan IO o muc thap (LOW = 0) */
    for (int i = 0; i < UI_TOG_COUNT; i++) {
        gpio_set_level(s_actuator_pins[i], 0);
    }
}

_Static_assert(UI_TOG_COUNT == NET_DEV_COUNT, "UI_TOG_COUNT phai bang NET_DEV_COUNT");

static int s_setpoint = 750;         /* pH Set Point (Auto 1), don vi 0.01 pH: 700 .. 800 */
static bool s_setup_done = false;    /* Trang thai da bam READY qua Sensor Setup khi khoi dong */
static void publish_state(void)
{
    int alert = (s_page >= UI_PAGE_ALERT0 && s_page <= UI_PAGE_ALERT5) ? s_page - UI_PAGE_ALERT0 : -1;
    int meas = (s_page == UI_PAGE_TIMER) ? s_timer_sec : -1;
    auto_ph_info_t auto_info;
    auto_ph_get_info(&auto_info);
    net_publish(s_tog, s_sensor.ph, s_sensor.temp, s_sensor.flow,
                s_sensor.ph_inc_empty, s_sensor.ph_dec_empty, s_sensor.balance_empty, s_sensor.no_flow, s_setpoint,
                alert, meas, s_setup_done, &auto_info);
}

static bool in_rect(const ui_rect_t *r, int x, int y)
{
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

/* ---------- Day anh tu flash ra man hinh ---------- */
/* src: con tro toi pixel (0,0) cua vung, stride: so byte moi hang trong nguon.
 * Flash khong DMA duoc nen copy tung khoi vao s_buf roi gui. bright: lam sang (hieu ung nhan nut). */
static void tft_blit_ex(const uint8_t *src, int stride, int x, int y, int w, int h, bool bright)
{
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > TFT_W || y + h > TFT_H) {
        return;
    }
    int per = (TFT_W * CHUNK_LINES) / w;
    uint8_t *buf = (uint8_t *)s_buf;
    tft_set_window(x, y, x + w - 1, y + h - 1);
    for (int j = 0; j < h; j += per) {
        int rows = h - j > per ? per : h - j;
        for (int k = 0; k < rows; k++) {
            memcpy(buf + (size_t)k * w * 2, src + (size_t)(j + k) * stride, (size_t)w * 2);
        }
        if (bright) {
            for (int i = 0; i < w * rows; i++) {
                uint16_t v = (uint16_t)((buf[2 * i] << 8) | buf[2 * i + 1]);
                int r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
                r += (31 - r) * 2 / 5;
                g += (63 - g) * 2 / 5;
                b += (31 - b) * 2 / 5;
                v = (uint16_t)((r << 11) | (g << 5) | b);
                buf[2 * i] = (uint8_t)(v >> 8);
                buf[2 * i + 1] = (uint8_t)(v & 0xFF);
            }
        }
        tft_tx(buf, (size_t)w * rows * 2, 1);
    }
}

static void tft_blit(const uint8_t *src, int stride, int x, int y, int w, int h)
{
    tft_blit_ex(src, stride, x, y, w, h, false);
}

static void blit_page_region(int page, const ui_rect_t *r, bool bright)
{
    tft_blit_ex(PAGE_IMG[page] + ((size_t)r->y * TFT_W + r->x) * 2, TFT_W * 2, r->x, r->y, r->w, r->h, bright);
}

static void blit_sprite(const uint8_t *spr, const ui_rect_t *r)
{
    tft_blit(spr, r->w * 2, r->x, r->y, r->w, r->h);
}

/* ---------- Truong so ---------- */
static bool s_slider_drag;           /* dang keo thanh set point */
static uint8_t s_sl_buf[271 * 23 * 2]; /* vung thanh ghep san truoc khi day ra man hinh (>= ui_slider.r.w * r.h * 2) */

/* ---------- Popup xac nhan pH Setpoint ---------- */
static bool s_popup_active = false;
static bool s_popup_pending = false;
static TickType_t s_popup_timer_deadline = 0;
static int s_setpoint_original = 750;
static int s_setpoint_pending = 750;

/* ---------- Trang thai Sensor pH Setup khi khoi dong ---------- */
static bool s_setup_retry_pending = false;
static TickType_t s_setup_retry_deadline = 0;

static void field_text(const ui_field_t *f, char *out)
{
    int n;
    if (f->kind == UI_KIND_SETPOINT) {
        n = s_setpoint < 0 ? 0 : (s_setpoint > 999 ? 999 : s_setpoint);
        snprintf(out, UI_FIELD_CH + 1, "%d.%02d", n / 100, n % 100);
    } else if (f->kind == UI_KIND_TIMER) {
        int s = s_timer_sec < 0 ? 0 : (s_timer_sec > 5999 ? 5999 : s_timer_sec);
        snprintf(out, UI_FIELD_CH + 1, "%02d:%02d", s / 60, s % 60);
    } else if (f->kind == UI_KIND_PH) {
        n = (int)(s_sensor.ph * 100.0f + 0.5f);
        n = n < 0 ? 0 : (n > 1400 ? 1400 : n);
        snprintf(out, UI_FIELD_CH + 1, "%02d.%02d", n / 100, n % 100);
    } else {
        float v = f->kind == UI_KIND_TEMP ? s_sensor.temp : s_sensor.flow;
        n = (int)(v * 10.0f + 0.5f);
        n = n < 0 ? 0 : (n > 999 ? 999 : n);
        snprintf(out, UI_FIELD_CH + 1, "%02d.%d", n / 10, n % 10);
    }
}

/* Ve lai cac truong so cua trang p neu chuoi thay doi */
static void fields_refresh(int p)
{
    if (s_popup_active && p == UI_PAGE_AUTO1) {
        return; /* Khong ve de len popup dang mo */
    }
    for (int i = 0; i < UI_FIELD_COUNT; i++) {
        const ui_field_t *f = &ui_fields[i];
        char txt[UI_FIELD_CH + 1];

        if (f->page != p) {
            continue;
        }
        field_text(f, txt);
        if (strcmp(txt, s_shown[i]) == 0) {
            continue;
        }
        for (int k = 0; k < UI_FIELD_CH && txt[k]; k++) {
            int gi = (txt[k] == '.' || txt[k] == ':') ? 10 : txt[k] - '0';
            const uint8_t *g = (gi >= 0 && gi <= 10) ? f->glyph[k][gi] : NULL;
            if (g) {
                blit_sprite(g, &f->slot[k]);
            }
        }
        strcpy(s_shown[i], txt);
    }
}

/* ---------- Thanh pH Set Point (Auto 1) ---------- */
/* Ghep: track rong / phan da to (cot < xs) + nui (alpha blend RGB565 big-endian), roi day ra man hinh */
static void slider_draw(void)
{
    const ui_slider_t *s = &ui_slider;
    int xs = (int)((s->x0 + (float)(s_setpoint - UI_SLIDER_MIN_X100) * s->w / 100.0f) / 4.8f);
    int kl = xs + s->kdx - s->r.x, kt = s->ky - s->r.y;

    for (int j = 0; j < s->r.h; j++) {
        for (int i = 0; i < s->r.w; i++) {
            const uint8_t *src = ((s->r.x + i < xs) ? s->full : s->empty) + ((size_t)j * s->r.w + i) * 2;
            uint8_t *dst = s_sl_buf + ((size_t)j * s->r.w + i) * 2;
            dst[0] = src[0];
            dst[1] = src[1];
        }
    }
    for (int j = 0; j < s->kh; j++) {
        for (int i = 0; i < s->kw; i++) {
            int a = s->alpha[j * s->kw + i];
            int px = kl + i, py = kt + j;
            if (a == 0 || px < 0 || px >= s->r.w || py < 0 || py >= s->r.h) {
                continue;
            }
            const uint8_t *k = s->knob + ((size_t)j * s->kw + i) * 2;
            uint8_t *d = s_sl_buf + ((size_t)py * s->r.w + px) * 2;
            int kv = (k[0] << 8) | k[1], dv = (d[0] << 8) | d[1];
            int r = (((kv >> 11) & 31) * a + ((dv >> 11) & 31) * (255 - a)) / 255;
            int g = (((kv >> 5) & 63) * a + ((dv >> 5) & 63) * (255 - a)) / 255;
            int b = ((kv & 31) * a + (dv & 31) * (255 - a)) / 255;
            int o = (r << 11) | (g << 5) | b;
            d[0] = (uint8_t)(o >> 8);
            d[1] = (uint8_t)(o & 0xFF);
        }
    }
    tft_blit(s_sl_buf, s->r.w * 2, s->r.x, s->r.y, s->r.w, s->r.h);
}

/* Dat set point (don vi 0.01 pH), ve lai neu dang o Auto 1 */
static void setpoint_apply(int sp)
{
    sp = sp < UI_SLIDER_MIN_X100 ? UI_SLIDER_MIN_X100 : (sp > UI_SLIDER_MAX_X100 ? UI_SLIDER_MAX_X100 : sp);
    if (sp == s_setpoint) {
        return;
    }
    s_setpoint = sp;
    auto_ph_notify_setpoint_changed();
    if (s_page == UI_PAGE_AUTO1) {
        slider_draw();
        fields_refresh(UI_PAGE_AUTO1);
    }
    publish_state();
}

/* Dat set point theo toa do x man hinh */
static void slider_set_from_x(int x)
{
    const ui_slider_t *s = &ui_slider;
    float v = (((float)x + 0.5f) * 4.8f - s->x0) / s->w; /* 0..1 */
    setpoint_apply(UI_SLIDER_MIN_X100 + (int)(v * (UI_SLIDER_MAX_X100 - UI_SLIDER_MIN_X100) + (v < 0 ? -0.5f : 0.5f)));
}

#define SP_NVS_NS "setpoint"
static void setpoint_load(void)
{
    nvs_handle_t h;
    int16_t v;
    if (nvs_open(SP_NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    if (nvs_get_i16(h, "sp", &v) == ESP_OK && v >= UI_SLIDER_MIN_X100 && v <= UI_SLIDER_MAX_X100) {
        s_setpoint = v;
    }
    nvs_close(h);
}

static void setpoint_save(void)
{
    nvs_handle_t h;
    if (nvs_open(SP_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i16(h, "sp", (int16_t)s_setpoint);
        nvs_commit(h);
        nvs_close(h);
    }
}

/* Hien thi hop thoai xac nhan Setpoint pH tren man hinh Auto 1 (nhu ban dau, dung chuan do hoa va font he thong) */
static void popup_confirm_show(void)
{
    s_popup_active = true;

    /* 1. Ve Card Modal duoc render chuan Segoe UI Bold dong bo mau sac voi Auto 1 */
    tft_blit(popup_card_img, POPUP_W * 2, POPUP_X, POPUP_Y, POPUP_W, POPUP_H);

    /* 2. Ve cac chu so Segoe UI Bold sac net cho gia tri pH Setpoint moi */
    int sp = s_setpoint_pending;
    int d0 = (sp / 100) % 10;
    int d1 = (sp / 10) % 10;
    int d2 = sp % 10;

    int dy = POPUP_Y + 48;

    /* Chu so dau tien (vd '7') */
    tft_blit(popup_digits[d0], POPUP_DIGIT_W * 2, POPUP_X + 96, dy, POPUP_DIGIT_W, POPUP_DIGIT_H);

    /* Dau cham '.' */
    tft_blit(popup_dot, POPUP_DOT_W * 2, POPUP_X + 110, dy, POPUP_DOT_W, POPUP_DOT_H);

    /* Chu so thu hai (vd '5') */
    tft_blit(popup_digits[d1], POPUP_DIGIT_W * 2, POPUP_X + 117, dy, POPUP_DIGIT_W, POPUP_DIGIT_H);

    /* Chu so thu ba (vd '0') */
    tft_blit(popup_digits[d2], POPUP_DIGIT_W * 2, POPUP_X + 131, dy, POPUP_DIGIT_W, POPUP_DIGIT_H);
}

/* Trang thai hien tai cua vung 2 trang thai:
 * - Bom (Auto 2): 1 = RUNNING (theo trang thai bom)
 * - Be chua (Auto 3, Manual 2):
 *     + Can hoa chat (+pH IO5, -pH IO6): 1 = LOW LEVEL (thieu hoa chat)
 *     + Be can bang (IO8): 1 = HIGH LEVEL (tran nuoc) */
static bool swap_state(int i)
{
    switch (i) {
    case UI_SW_APUMP_CIRC:
        return s_tog[UI_TOG_PUMP_CIRC];
    case UI_SW_APUMP_INC:
        return s_tog[UI_TOG_PUMP_INC];
    case UI_SW_APUMP_DEC:
        return s_tog[UI_TOG_PUMP_DEC];
    case UI_SW_ATANK_INC:
    case UI_SW_MTANK_INC:
        return s_sensor.ph_inc_empty;
    case UI_SW_ATANK_DEC:
    case UI_SW_MTANK_DEC:
        return s_sensor.ph_dec_empty;
    default:
        return s_sensor.balance_empty;
    }
}

static void swaps_refresh(int p)
{
    for (int i = 0; i < UI_SW_COUNT; i++) {
        if (ui_swaps[i].page != p) {
            continue;
        }
        uint8_t st = swap_state(i) ? 1 : 0;
        if (st != s_sw_shown[i]) {
            blit_sprite(ui_swaps[i].img[st], &ui_swaps[i].r);
            s_sw_shown[i] = st;
        }
    }
}

static void wifi_banner_draw(int p)
{
    if (p != UI_PAGE_SETUP && p != UI_PAGE_P0) {
        return;
    }
    wifi_mgr_status_t wst;
    wifi_mgr_get_status(&wst);
    char buf[80];
    uint16_t fg;
    if (wst.sta_connected && wst.sta_ip[0]) {
        snprintf(buf, sizeof(buf), " STA: http://%s/ ", wst.sta_ip);
        fg = C_CYAN;
    } else {
        const char *ap_ip = wst.ap_ip[0] ? wst.ap_ip : AP_STATIC_IP;
        snprintf(buf, sizeof(buf), " AP: %s (%s) ", wst.ap_ssid[0] ? wst.ap_ssid : "PoolCtrl", ap_ip);
        fg = C_YELLOW;
    }
    tft_draw_text_center(TFT_W / 2, 230, buf, 1, fg, C_BLACK);
}

/* ---------- Trang ---------- */
static void page_draw(int p)
{
    s_page = p;
    tft_blit(PAGE_IMG[p], TFT_W * 2, 0, 0, TFT_W, TFT_H); /* anh nen = so + toggle + trang thai mac dinh */
    for (int i = 0; i < UI_FIELD_COUNT; i++) {
        strcpy(s_shown[i], ui_fields[i].def);
    }
    for (int i = 0; i < UI_SW_COUNT; i++) {
        s_sw_shown[i] = ui_swaps[i].def;
    }
    fields_refresh(p);
    swaps_refresh(p);
    if (p == UI_PAGE_AUTO1) {
        slider_draw();
    }
    for (int i = 0; i < UI_TOG_COUNT; i++) {
        if (ui_toggles[i].page == p && s_tog[i] != (bool)ui_toggles[i].def_on) {
            blit_sprite(ui_toggles[i].img[s_tog[i]], &ui_toggles[i].r);
        }
    }
    publish_state();
    wifi_banner_draw(p);
}

/* Bat/tat thiet bi (tu cam ung, web hoac tu Auto pH Controller). Chi goi tu task chinh vi ve man hinh khong an toan da luong */
void app_toggle_set(int i, bool on)
{
    if (i < 0 || i >= UI_TOG_COUNT) {
        return;
    }
    if (s_tog[i] == on) {
        if (ui_toggles[i].page == s_page) {
            blit_sprite(ui_toggles[i].img[on], &ui_toggles[i].r);
        }
        return;
    }
    s_tog[i] = on;
    if (ui_toggles[i].page == s_page) {
        blit_sprite(ui_toggles[i].img[on], &ui_toggles[i].r);
    }
    swaps_refresh(s_page);
    actuator_set(i, on);
    sensors_notify_pumps_state(s_tog[UI_TOG_PUMP_CIRC], s_tog[UI_TOG_PUMP_INC], s_tog[UI_TOG_PUMP_DEC]);
    publish_state();
}

static inline void toggle_set(int i, bool on)
{
    app_toggle_set(i, on);
}

int app_get_setpoint(void)
{
    return s_setpoint;
}

static void button_fx(const ui_button_t *b)
{
    blit_page_region(s_page, &b->r, true);
    vTaskDelay(pdMS_TO_TICKS(FX_MS));
    blit_page_region(s_page, &b->r, false);
}

/* ---------- Page 0 / canh bao ---------- */
static bool page_is_alert(int p)
{
    return p >= UI_PAGE_ALERT0 && p <= UI_PAGE_ALERT5;
}

/* 0 pH cao, 1 pH thap, 2 mat dong chay, 3 be can bang rong, 4 het +pH, 5 het -pH */
static bool alert_active(int k)
{
    if (k < 0 || k >= ALERT_COUNT) {
        return false;
    }
    TickType_t now = xTaskGetTickCount();
    if ((int32_t)(s_alert_snooze_until[k] - now) > 0) {
        return false; /* Canh bao dang duoc tam tat trong 5 phut (snooze) */
    }
    float sp = (float)s_setpoint / 100.0f;
    switch (k) {
    case 0:
        /* Canh bao pH cao khi pH thuc te lon hon Setpoint 0.3 */
        return s_sensor.ph > (sp + ALERT_PH_OFFSET);
    case 1:
        /* Canh bao pH thap khi pH thuc te nho hon Setpoint 0.3 */
        return s_sensor.ph < (sp - ALERT_PH_OFFSET);
    case 2:
        return s_tog[UI_TOG_PUMP_CIRC] && s_sensor.no_flow; /* Chi canh bao khi bat bom tuan hoan ma mat dong chay */
    case 3:
        return s_sensor.balance_empty;
    case 4:
        return s_sensor.ph_inc_empty;
    default:
        return s_sensor.ph_dec_empty;
    }
}

/* Canh bao ke tiep sau 'last' (vong tron); calib = 1 -> luon hien du 6 trang. -1 neu khong co */
static int alert_next(int last)
{
    TickType_t now = xTaskGetTickCount();
    for (int i = 1; i <= ALERT_COUNT; i++) {
        int k = (last + i + ALERT_COUNT) % ALERT_COUNT;
        if ((int32_t)(s_alert_snooze_until[k] - now) > 0) {
            continue; /* Canh bao dang bi tam tat 5 phut */
        }
        if (calib || alert_active(k)) {
            return k;
        }
    }
    return -1;
}

static void go_home(TickType_t now)
{
    page_draw(UI_PAGE_P0);
    s_home_alert = -1;
    s_home_deadline = now + pdMS_TO_TICKS(HOME_SHOW_MS);
}

void app_go_home(void)
{
    go_home(xTaskGetTickCount());
}

/* Tat/snooze canh bao k trong 5 phut (ALERT_SNOOZE_MS) */
void app_alert_snooze(int k)
{
    if (k < 0 || k >= ALERT_COUNT) {
        return;
    }
    TickType_t now = xTaskGetTickCount();
    s_alert_snooze_until[k] = now + pdMS_TO_TICKS(ALERT_SNOOZE_MS);
    printf("[ALERT] Nut X duoc bam! Da tat canh bao %d trong 5 phut (snooze 5 min).\n", k);
    if (page_is_alert(s_page)) {
        go_home(now);
    }
    publish_state();
}

/* Tai Page 0: sau 5 s hien canh bao ke tiep 5 s, roi lai Page 0 ... */
static void home_cycle(TickType_t now)
{
    if (s_page != UI_PAGE_P0 && !page_is_alert(s_page)) {
        return;
    }
    if ((int32_t)(now - s_home_deadline) < 0) {
        return;
    }
    if (s_page == UI_PAGE_P0) {
        int k = alert_next(s_home_alert);
        if (k >= 0) {
            s_home_alert = k;
            page_draw(UI_PAGE_ALERT0 + k);
            s_home_deadline = now + pdMS_TO_TICKS(ALERT_SHOW_MS);
        } else {
            s_home_deadline = now + pdMS_TO_TICKS(HOME_SHOW_MS);
        }
    } else {
        page_draw(UI_PAGE_P0);
        s_home_deadline = now + pdMS_TO_TICKS(HOME_SHOW_MS);
    }
}

/* Do pH: dem nguoc, het gio -> cap nhat gia tri moi va quay ve trang truoc khi bam MEASURE */
static void measure_tick(TickType_t now)
{
    if (s_page != UI_PAGE_TIMER) {
        return;
    }
    if ((int32_t)(s_measure_end - now) <= 0) {
        sensors_update();
        publish_state();
        page_draw(s_measure_return);
        s_idle_deadline = now + pdMS_TO_TICKS(s_idle_timeout_ms);
        return;
    }
    int32_t left_ms = (int32_t)pdTICKS_TO_MS((uint32_t)(s_measure_end - now));
    int sec = (left_ms + 999) / 1000;
    if (sec != s_timer_sec) {
        s_timer_sec = sec;
        fields_refresh(UI_PAGE_TIMER);
        publish_state();
    }
}

static void start_measure(void)
{
    s_timer_sec = MEASURE_MS / 1000;
    s_measure_end = xTaskGetTickCount() + pdMS_TO_TICKS(MEASURE_MS);
    page_draw(UI_PAGE_TIMER);
}

static void handle_tap(int x, int y)
{
    /* 1. Xu ly cham khi popup confirm dang mo */
    if (s_popup_active) {
        ui_rect_t r_ok = {55, 136, 102, 46};
        ui_rect_t r_ex = {162, 136, 102, 46};

        if (in_rect(&r_ok, x, y)) {
            s_popup_active = false;
            s_popup_pending = false;
            setpoint_apply(s_setpoint_pending);
            setpoint_save();
            auto_ph_enable(true);
            /* Sau khi set xong thi man hinh dem 30s bat dau. Sau do thi bat dau bom hoa chat */
            s_measure_return = UI_PAGE_AUTO1;
            start_measure();
            publish_state();
            printf("[AUTO] Da CONFIRM Setpoint %d.%02d -> KICH HOAT Auto pH Balance va bat dau dem nguoc 30s!\n",
                   s_setpoint / 100, s_setpoint % 100);
            return;
        } else if (in_rect(&r_ex, x, y)) {
            s_popup_active = false;
            s_popup_pending = false;
            s_setpoint = s_setpoint_original;
            auto_ph_enable(false);
            page_draw(UI_PAGE_AUTO1);
            publish_state();
            printf("[SETPOINT] Da HUY BO (EXIT), giu nguyen pH Setpoint: %d.%02d, khong co gi xay ra!\n", s_setpoint / 100, s_setpoint % 100);
            return;
        }
        return; /* Dang hien popup thi bo qua cac cham ngoai le */
    }

    if (page_is_alert(s_page)) {
        /* Nut X nam o goc tren ben phai: x: 250..320, y: 0..70 */
        ui_rect_t r_close = {250, 0, 70, 70};
        if (in_rect(&r_close, x, y)) {
            int k = s_page - UI_PAGE_ALERT0;
            app_alert_snooze(k);
            return;
        }
        /* Cham ngoai nut X tren trang Alert -> chuyen sang Page 1 nhu binh thuong */
        s_setup_retry_pending = false;
        page_draw(UI_PAGE_P1);
        return;
    }

    if (s_page == UI_PAGE_P0) { /* cham bat ky tai Page 0 -> Page 1 */
        s_setup_retry_pending = false; /* Dang tuong tac chuyen trang thi huy retry */
        page_draw(UI_PAGE_P1);
        return;
    }

    /* Neu co pending timer tu truoc va nguoi dung nhan nut khac thi huy */
    if (s_popup_pending) {
        s_popup_pending = false;
        s_setpoint = s_setpoint_original;
    }
    for (int i = 0; i < UI_BTN_COUNT; i++) {
        const ui_button_t *b = &ui_buttons[i];
        if (b->page != s_page || !in_rect(&b->hit, x, y)) {
            continue;
        }
        switch (b->id) {
        case UI_BTN_AUTO:
            page_draw(UI_PAGE_AUTO1);
            publish_state();
            break;
        case UI_BTN_MANUAL:
            auto_ph_enable(false);
            page_draw(UI_PAGE_MAN1);
            publish_state();
            break;
        case UI_BTN_HOME: /* Auto/Manual -> Page 1, Page 1 -> Page 0 */
            if (s_page == UI_PAGE_P1) {
                go_home(xTaskGetTickCount());
            } else {
                page_draw(UI_PAGE_P1);
            }
            break;
        case UI_BTN_BACK:
            if (s_page == UI_PAGE_SETUP) {
                button_fx(b);
                /* Bấm Exit ở Sensor Setup -> thoat ve Page 0 */
                go_home(xTaskGetTickCount());
                /* 5s sau lai hien thi Sensor Setup va doi tiep neu chua Ready */
                if (!s_setup_done) {
                    s_setup_retry_pending = true;
                    s_setup_retry_deadline = xTaskGetTickCount() + pdMS_TO_TICKS(5000);
                }
            } else {
                page_draw(s_page - 1);
            }
            break;
        case UI_BTN_NEXT:
            page_draw(s_page + 1);
            break;
        case UI_BTN_MEASURE: /* Nhay thang sang do pH (30s) */
            button_fx(b);
            s_measure_return = (s_page == UI_PAGE_P0 || page_is_alert(s_page) || s_page == UI_PAGE_SETUP)
                                   ? UI_PAGE_P1
                                   : s_page;
            start_measure();
            break;
        case UI_BTN_READY: /* Nguoi dung bam Ready tai Sensor Setup -> cho vao he thong binh thuong */
            button_fx(b);
            s_setup_done = true;
            s_setup_retry_pending = false;
            go_home(xTaskGetTickCount());
            publish_state();
            break;
        default: /* ABOUT: chi hieu ung nhan */
            button_fx(b);
            break;
        }
        return;
    }
    if (s_page == ui_slider.page && in_rect(&ui_slider.hit, x, y)) {
        if (!s_popup_pending) {
            s_setpoint_original = s_setpoint; /* Luu lai gia tri ban dau truoc khi keo */
        }
        s_popup_pending = false; /* Reset timer neu cham lai vao slider */
        s_slider_drag = true;
        slider_set_from_x(x);
        s_setpoint_pending = s_setpoint;
        return;
    }
    for (int i = 0; i < UI_TOG_COUNT; i++) {
        if (ui_toggles[i].page == s_page && in_rect(&ui_toggles[i].hit, x, y)) {
            toggle_set(i, !s_tog[i]);
            return;
        }
    }
}

void app_main(void)
{
    /* 1. Khoi tao tat ca cac chan IO thiet bi chap hanh o muc LOW ngay khi vua bat nguon */
    for (int i = 0; i < UI_TOG_COUNT; i++) {
        s_tog[i] = false; /* Ban dau tat ca thiet bi deu OFF */
    }
    actuators_init();

    /* Khoi tao cac cam bien (pH IO4, Hoa chat IO5/6, Be can bang IO36, Luu luong IO40, Nhiet do DS18B20 IO47) */
    sensors_init();
    sensors_update();
    auto_ph_init();

    /* 2. Wi-Fi + Web Server: Khoi dong SOM NHAT de dien thoai luon tim thay AP */
    publish_state();
    net_start();

    /* 3. Khoi tao man hinh TFT va Cam ung (dung tham so NVS hoac timeout 4s khong bao gio treo) */
    tft_init();
    touch_init();
    touch_calibrate(false);
    publish_state();
    setpoint_load();

    /* Sau khi khoi dong: hien thi trang Sensor pH Setup truoc */
    s_page = UI_PAGE_SETUP;
    page_draw(UI_PAGE_SETUP);
    s_idle_deadline = xTaskGetTickCount() + pdMS_TO_TICKS(s_idle_timeout_ms);
    s_sensor_deadline = xTaskGetTickCount() + pdMS_TO_TICKS(SENSOR_PERIOD_MS);

    bool touching = false;
    int press_cnt = 0;
    int release_cnt = 0;

    while (1) {
        int x, y;
        TickType_t now = xTaskGetTickCount();

        /* Xu ly cam ung voi bo loc chong nhieu Wi-Fi RF kep */
        if (touch_get(&x, &y)) {
            release_cnt = 0;
            if (press_cnt < 10) {
                press_cnt++;
            }
            /* Yeu cau 2 mau hop le lien tiep de xac nhan cham that */
            if (press_cnt >= 2 && !touching) {
                touching = true;
                s_idle_deadline = now + pdMS_TO_TICKS(s_idle_timeout_ms);
                handle_tap(x, y);
            } else if (touching && s_slider_drag && s_page == ui_slider.page) {
                s_idle_deadline = now + pdMS_TO_TICKS(s_idle_timeout_ms);
                slider_set_from_x(x);
                s_setpoint_pending = s_setpoint;
            }
        } else {
            press_cnt = 0;
            /* Nha tay sau 3 lan lien tiep khong co tin hieu cham (~15ms) */
            if (touching && ++release_cnt >= 3) {
                touching = false;
                release_cnt = 0;
                if (s_slider_drag) {
                    s_slider_drag = false;
                    /* Buong tay khoi thanh trượt: neu gia tri co thay doi, hen gio 2s de hien popup confirm */
                    if (s_setpoint != s_setpoint_original) {
                        s_setpoint_pending = s_setpoint;
                        s_popup_timer_deadline = now + pdMS_TO_TICKS(2000); /* 2 giay sau */
                        s_popup_pending = true;
                        printf("[SLIDER] Buong tay, hen gio 2s hien popup confirm (Pending: %d.%02d)\n",
                               s_setpoint_pending / 100, s_setpoint_pending % 100);
                    }
                }
            }
        }

        /* Kiem tra timer 2s sau khi buong slider de hien popup confirm */
        if (s_popup_pending && !s_popup_active && s_page == UI_PAGE_AUTO1 && !s_slider_drag && !touching) {
            if ((int32_t)(now - s_popup_timer_deadline) >= 0) {
                s_popup_pending = false;
                popup_confirm_show();
            }
        }

        /* Lenh tu web (dien thoai dieu khien) */
        int cid;
        int cval;
        while (net_poll_cmd(&cid, &cval)) {
            /* Gia han thoi gian sang man hinh khi co lenh tu dien thoai */
            s_idle_deadline = now + pdMS_TO_TICKS(s_idle_timeout_ms);

            if (cid == NET_CMD_SETPOINT) {
                setpoint_apply(cval);
                setpoint_save();
                continue;
            }
            if (cid == NET_CMD_AUTO_ENABLE) {
                auto_ph_enable(cval != 0);
                publish_state();
                continue;
            }
            if (cid == NET_CMD_SETUP_READY) {
                s_setup_done = true;
                s_setup_retry_pending = false;
                if (s_page == UI_PAGE_SETUP) {
                    go_home(now);
                }
                publish_state();
                continue;
            }
            if (cid == NET_CMD_ALERT_SNOOZE) {
                app_alert_snooze(cval);
                continue;
            }
            if (cid == NET_CMD_MEASURE) {
                if (s_page != UI_PAGE_TIMER) {
                    s_measure_return = (s_page == UI_PAGE_SETUP || s_page == UI_PAGE_P0 || page_is_alert(s_page))
                                           ? UI_PAGE_P1
                                           : s_page;
                    start_measure();
                }
                continue;
            }
            bool con = cval != 0;
            /* Chuyen sang trang chua thiet bi do de dong bo ngay (tru khi dang do pH) */
            if (cid >= 0 && cid < UI_TOG_COUNT && s_page != UI_PAGE_SETUP && s_page != UI_PAGE_TIMER &&
                s_page != ui_toggles[cid].page) {
                page_draw(ui_toggles[cid].page);
            }
            toggle_set(cid, con);
        }

        /* Cap nhat gia tri cam bien dinh ky */
        if ((int32_t)(now - s_sensor_deadline) >= 0) {
            s_sensor_deadline = now + pdMS_TO_TICKS(SENSOR_PERIOD_MS);
            sensors_update();
            fields_refresh(s_page);
            swaps_refresh(s_page);
            publish_state();

            /* Neu dang o Page 0 va phat hien co cam bien can nuoc/hoa chat, lap tuc chuyen sang trang Canh bao */
            if (s_page == UI_PAGE_P0) {
                int k = alert_next(-1);
                if (k >= 0 && k != s_home_alert) {
                    s_home_alert = k;
                    page_draw(UI_PAGE_ALERT0 + k);
                    s_home_deadline = now + pdMS_TO_TICKS(ALERT_SHOW_MS);
                }
            }
        }

        measure_tick(now);
        home_cycle(now);

        /* Neu thoat ve Page 0 ma chua Ready: 5s sau tu dong hien lai Sensor Setup va doi tiep */
        if (s_setup_retry_pending && !s_setup_done && s_page == UI_PAGE_P0 && !s_popup_active && !s_popup_pending) {
            if ((int32_t)(now - s_setup_retry_deadline) >= 0) {
                s_setup_retry_pending = false;
                page_draw(UI_PAGE_SETUP);
            }
        }

        /* Khong cham IDLE_TIMEOUT -> Page 0 (neu dang chay Auto pH thi luon nam o Auto 1/3, khong tu thoat ve Home) */
        if (!auto_ph_is_enabled() && !s_popup_active && !s_popup_pending && s_page != UI_PAGE_P0 && !page_is_alert(s_page) && s_page != UI_PAGE_SETUP && s_page != UI_PAGE_TIMER &&
            (int32_t)(now - s_idle_deadline) >= 0) {
            go_home(now);
        }

        /* Cap nhat Wi-Fi banner khi thay doi trang thai ket noi hoac IP */
        static int s_wifi_banner_timer = 0;
        static bool s_last_wifi_conn = false;
        static char s_last_wifi_ip[16] = {0};
        if (++s_wifi_banner_timer >= 50) {
            s_wifi_banner_timer = 0;
            if (s_page == UI_PAGE_SETUP || s_page == UI_PAGE_P0) {
                wifi_mgr_status_t wst;
                wifi_mgr_get_status(&wst);
                if (wst.sta_connected != s_last_wifi_conn || strcmp(wst.sta_ip, s_last_wifi_ip) != 0) {
                    s_last_wifi_conn = wst.sta_connected;
                    strlcpy(s_last_wifi_ip, wst.sta_ip, sizeof(s_last_wifi_ip));
                    wifi_banner_draw(s_page);
                }
            }
        }

        /* Vong lap dieu khien can bang pH tu dong (phi dong bo, non-blocking) */
        auto_ph_loop();

        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

