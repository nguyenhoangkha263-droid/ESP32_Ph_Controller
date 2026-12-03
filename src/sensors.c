/*
 * swimming Pool pH Control - Sensor Drivers Implementation (ESP32-S3)
 *
 * Cac cam bien:
 * - pH: IO4 (ADC1_CH3)
 * - Hoa chat +pH can: IO5 (Digital)
 * - Hoa chat -pH can: IO6 (Digital)
 * - Muc nuoc be can bang: IO36 (Digital)
 * - Xung luu luong: IO40 (Digital / Interrupt)
 * - Nhiet do DS18B20: IO47 (1-Wire)
 */
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"

#include "sensors.h"

static const char *TAG = "SENSORS";

/* Biến lưu trữ dữ liệu cảm biến toàn cục */
static sensor_reading_t s_cached_data = {
    .ph = 7.25f,
    .temp = 37.5f,
    .flow = 0.0f,
    .flow_pulses = 0,
    .total_liters = 0.0f,
    .ph_inc_empty = false,
    .ph_dec_empty = false,
    .balance_empty = false,
    .no_flow = true,
    .temp_valid = false,
};

static portMUX_TYPE s_sensors_mux = portMUX_INITIALIZER_UNLOCKED;

/* =========================================================================
 * 1. DRIVER CẢM BIẾN LƯU LƯỢNG (FLOW SENSOR - GPIO40)
 * ========================================================================= */
static volatile uint32_t s_flow_pulse_counter = 0;
static portMUX_TYPE s_flow_mux = portMUX_INITIALIZER_UNLOCKED;
static int64_t s_last_flow_time_us = 0;

static void IRAM_ATTR flow_pulse_isr(void *arg)
{
    s_flow_pulse_counter++;
}

static esp_err_t flow_sensor_init(void)
{
    /* 1. Giải phóng IO40 khỏi MTDO/JTAG */
    gpio_reset_pin((gpio_num_t)PIN_SENSOR_FLOW);

    /* 2. Cấu hình GPIO input với PULL-UP nội; bắt buộc để intr_type = DISABLE khi config */
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << PIN_SENSOR_FLOW),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE, /* Bắt buộc DISABLE lúc gpio_config để tránh xung đột ngắt trực tiếp */
    };
    esp_err_t err = gpio_config(&io_conf);
    if (err != ESP_OK) return err;

    /* 3. Cài đặt ISR Service nếu chưa có */
    err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "Loi cai dat GPIO ISR service: %s", esp_err_to_name(err));
        return err;
    }

    /* 4. Cài đặt loại ngắt là FALLING (Cạnh xuống - NEGEDGE) chuẩn Arduino */
    gpio_set_intr_type((gpio_num_t)PIN_SENSOR_FLOW, GPIO_INTR_NEGEDGE);

    /* 5. Gán ISR handler vào GPIO ISR Service */
    gpio_isr_handler_remove((gpio_num_t)PIN_SENSOR_FLOW);
    err = gpio_isr_handler_add((gpio_num_t)PIN_SENSOR_FLOW, flow_pulse_isr, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Loi gan ISR cho IO%d: %s", PIN_SENSOR_FLOW, esp_err_to_name(err));
        return err;
    }

    s_flow_pulse_counter = 0;
    s_last_flow_time_us = esp_timer_get_time();
    ESP_LOGI(TAG, "Flow sensor da khoi tao thanh cong tren IO%d (FALLING / NEGEDGE)", PIN_SENSOR_FLOW);
    return ESP_OK;
}

/* =========================================================================
 * 2. DRIVER CẢM BIẾN pH ANALOG (ADC1_CH3 - GPIO4)
 * ========================================================================= */
static adc_oneshot_unit_handle_t s_adc1_handle = NULL;
static adc_cali_handle_t s_adc1_cali_handle = NULL;
static bool s_adc1_cali_enabled = false;

static esp_err_t ph_sensor_init(void)
{
    adc_oneshot_unit_init_cfg_t init_cfg = {
        .unit_id = ADC_UNIT_1,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    esp_err_t ret = adc_oneshot_new_unit(&init_cfg, &s_adc1_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Loi khoi tao ADC1 unit: %s", esp_err_to_name(ret));
        return ret;
    }

    adc_oneshot_chan_cfg_t chan_cfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    /* Kenh do pH: ADC1_CH3 (IO4) */
    ret = adc_oneshot_config_channel(s_adc1_handle, ADC_CHANNEL_3, &chan_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Loi cau hinh kenh ADC1_CH3 (IO4): %s", esp_err_to_name(ret));
        return ret;
    }
    /* Kenh do muc can +pH: ADC1_CH4 (IO5: ~0.1V can, ~0.4V co nuoc) */
    adc_oneshot_config_channel(s_adc1_handle, ADC_CHANNEL_4, &chan_cfg);
    /* Kenh do muc can -pH: ADC1_CH5 (IO6: ~0.1V can, ~0.4V co nuoc) */
    adc_oneshot_config_channel(s_adc1_handle, ADC_CHANNEL_5, &chan_cfg);
    /* Kenh do muc be can bang: ADC1_CH7 (IO8: ~0.1V can, ~0.4V co nuoc) */
    adc_oneshot_config_channel(s_adc1_handle, ADC_CHANNEL_7, &chan_cfg);

    /* Hiệu chuẩn đường cong (Curve Fitting) cho ESP32-S3 */
    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id = ADC_UNIT_1,
        .chan = ADC_CHANNEL_3,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_adc1_cali_handle) == ESP_OK) {
        s_adc1_cali_enabled = true;
        ESP_LOGI(TAG, "ADC Cali: Da bat Curve Fitting thanh cong");
    } else {
        ESP_LOGW(TAG, "ADC Cali: Dung cong thuc suy luy tuyen tinh mac dinh");
    }

    return ESP_OK;
}

/* Bien theo doi trang thai hoat dong cua cac bom de chong nhiễu dien tu ADC */
static bool s_pumps_running = false;
static int64_t s_pumps_stopped_time_us = 0;

void sensors_notify_pumps_state(bool pump_circ, bool pump_inc, bool pump_dec)
{
    bool any = pump_circ || pump_inc || pump_dec;
    if (any) {
        s_pumps_running = true;
    } else {
        if (s_pumps_running) {
            /* Vua dung toan bo cac bom: bat dau tinh thoi gian cho 1 giay */
            s_pumps_stopped_time_us = esp_timer_get_time();
        }
        s_pumps_running = false;
    }
}

bool sensors_pumps_busy(void)
{
    if (s_pumps_running) {
        return true;
    }
    if (s_pumps_stopped_time_us > 0) {
        int64_t elapsed_us = esp_timer_get_time() - s_pumps_stopped_time_us;
        if (elapsed_us < 1000000ULL) { /* Chua du 1 giay (1.0s) sau khi dung bom */
            return true;
        }
    }
    return false;
}

static float ph_sensor_read_full(int *out_adc_mv, float *out_sensor_mv)
{
    static float s_ema_sensor_mv = 0.0f;
    static bool s_ema_init = false;
    static float s_last_stable_ph = 7.0f;
    static int s_last_adc_mv = 1200;

    if (!s_adc1_handle) {
        if (out_adc_mv) *out_adc_mv = 0;
        if (out_sensor_mv) *out_sensor_mv = 0.0f;
        return 7.0f;
    }

    /* 0. CHỐNG NHIỄU ĐIỆN TỪ KHI BƠM HOẠT ĐỘNG
     * Khi 1 trong 3 bơm đang chạy, hoặc vừa dừng chưa đủ 1 giây:
     * NGỪNG ĐỌC ADC từ cảm biến, giữ nguyên giá trị pH ổn định trước đó */
    if (sensors_pumps_busy()) {
        if (out_adc_mv) *out_adc_mv = s_last_adc_mv;
        if (out_sensor_mv) *out_sensor_mv = s_ema_sensor_mv;
        return s_last_stable_ph;
    }

    /* 1. LẤY MẪU CHỐNG NHIỄU SÓNG HÀI AC 50Hz/60Hz (Oversampling)
     * Lấy 64 mẫu trải dài trong 25.6 ms (64 * 400 us = 25.6 ms > 20ms chu kỳ sóng AC 50Hz)
     * Triệt tiêu hoàn toàn sóng gợn và cảm ứng điện từ từ động cơ bơm và biến áp xung quanh */
    #define PH_SAMPLES 64
    int samples[PH_SAMPLES];
    for (int i = 0; i < PH_SAMPLES; i++) {
        adc_oneshot_read(s_adc1_handle, ADC_CHANNEL_3, &samples[i]);
        esp_rom_delay_us(400);
    }

    /* 2. SẮP XẾP VÀ LỌC TRUNG VỊ CẮT TỈA (Trimmed Median Filter)
     * Sắp xếp chèn (Insertion sort) */
    for (int i = 1; i < PH_SAMPLES; i++) {
        int key = samples[i];
        int j = i - 1;
        while (j >= 0 && samples[j] > key) {
            samples[j + 1] = samples[j];
            j--;
        }
        samples[j + 1] = key;
    }

    /* Cắt bỏ 14 mẫu thấp nhất và 14 mẫu cao nhất (loại bỏ xung gai nhiễu),
     * chỉ lấy trung bình 36 mẫu nằm ở trung tâm ổn định nhất */
    int sum = 0;
    for (int i = 14; i < 50; i++) {
        sum += samples[i];
    }
    int raw_val = sum / 36;

    int voltage_mv = 0;
    if (s_adc1_cali_enabled && s_adc1_cali_handle) {
        adc_cali_raw_to_voltage(s_adc1_cali_handle, raw_val, &voltage_mv);
    } else {
        voltage_mv = raw_val * 3100 / 4095;
    }
    s_last_adc_mv = voltage_mv;

    /* Khôi phục điện áp gốc của cảm biến trước cầu phân áp 10k/20k (nhân 1.5) */
    float sensor_voltage_mv = (float)voltage_mv * PH_DIVIDER_RATIO;

    /* 3. BỘ LỌC THÍCH NGHI ĐA TẦNG DUAL-ZONE ADAPTIVE EMA
     * - Khi cắm vào môi trường mới (bước nhảy điện áp lớn): Tự động chuyển sang chế độ
     *   BÁM SIÊU NHANH (Fast tracking, alpha lớn từ 0.50 đến 0.85) để hiển thị ngay kết quả.
     * - Khi ở trạng thái ổn định (nhiễu vi sai nhỏ quanh giá trị thực): Tự động chuyển sang
     *   LỌC SIÊU MỊN (Ultra-smooth, alpha cực nhỏ 0.035) để số đứng yên bất động, không rung lắc.
     */
    if (!s_ema_init) {
        s_ema_sensor_mv = sensor_voltage_mv;
        s_ema_init = true;
    } else {
        float diff = fabsf(sensor_voltage_mv - s_ema_sensor_mv);

        float alpha;
        if (diff > 120.0f) {
            /* Cắm môi trường mới hoàn toàn (bước nhảy > 1.5 pH): bám gần như tức thì trong 1-2s */
            alpha = 0.80f;
        } else if (diff > 50.0f) {
            /* Thay đổi lớn (> 0.6 pH): bám nhanh */
            alpha = 0.50f;
        } else if (diff > 20.0f) {
            /* Đang hội tụ vào giá trị mới (> 0.25 pH): làm mượt vừa */
            alpha = 0.20f;
        } else if (diff > 8.0f) {
            /* Tiến sát điểm cân bằng (~0.1 pH): thu hẹp dao động */
            alpha = 0.08f;
        } else {
            /* Môi trường ổn định (nhiễu nhỏ <= 8mV ~ 0.09 pH):
             * LỌC CỰC MẠNH (alpha = 0.035) loại bỏ 96.5% dao động, giúp số pH hoàn toàn đứng yên */
            alpha = 0.035f;
        }

        s_ema_sensor_mv = s_ema_sensor_mv + alpha * (sensor_voltage_mv - s_ema_sensor_mv);
    }

    if (out_adc_mv) *out_adc_mv = voltage_mv;
    if (out_sensor_mv) *out_sensor_mv = s_ema_sensor_mv;

    /* 4. TÍNH TOÁN pH THEO PHƯƠNG PHÁP HIỆU CHUẨN TUYẾN TÍNH 2 ĐIỂM (pH 4.01 & 9.18) */
    float ph = PH_CALI_POINT1_PH + PH_CALI_SLOPE * (s_ema_sensor_mv - PH_CALI_POINT1_MV) + PH_CALI_OFFSET;

    /* Giới hạn dải đo hợp lệ 0.00 .. 14.00 */
    if (ph < 0.0f) ph = 0.0f;
    if (ph > 14.0f) ph = 14.0f;

    /* 5. BỘ KHÓA CHỐNG RUNG CHỮ SỐ THẬP PHÂN (Display Hysteresis Deadband)
     * Nếu độ lệch pH nhỏ hơn 0.02 (nhiễu vi sai của bit cuối ADC), giữ nguyên giá trị ổn định
     * Chỉ khi độ pH thực sự thay đổi >= 0.02 thì số mới chuyển dịch sang giá trị mới */
    if (fabsf(ph - s_last_stable_ph) < 0.02f) {
        ph = s_last_stable_ph;
    } else {
        s_last_stable_ph = ph;
    }

    return ph;
}

/* =========================================================================
 * 3. DRIVER CẢM BIẾN NHIỆT ĐỘ DS18B20 (1-WIRE - GPIO47)
 * ========================================================================= */
static portMUX_TYPE s_onewire_mux = portMUX_INITIALIZER_UNLOCKED;

static esp_err_t ds18b20_init(void)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << PIN_SENSOR_DS18B20),
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t ret = gpio_config(&io_conf);
    gpio_set_level((gpio_num_t)PIN_SENSOR_DS18B20, 1);
    return ret;
}

static int ds18b20_reset(void)
{
    gpio_set_level((gpio_num_t)PIN_SENSOR_DS18B20, 0);
    esp_rom_delay_us(480);
    gpio_set_level((gpio_num_t)PIN_SENSOR_DS18B20, 1);
    esp_rom_delay_us(70);

    int presence = gpio_get_level((gpio_num_t)PIN_SENSOR_DS18B20);
    esp_rom_delay_us(410);

    return (presence == 0) ? 0 : -1;
}

static void ds18b20_write_bit(int bit)
{
    portENTER_CRITICAL(&s_onewire_mux);
    if (bit) {
        gpio_set_level((gpio_num_t)PIN_SENSOR_DS18B20, 0);
        esp_rom_delay_us(6);
        gpio_set_level((gpio_num_t)PIN_SENSOR_DS18B20, 1);
        esp_rom_delay_us(64);
    } else {
        gpio_set_level((gpio_num_t)PIN_SENSOR_DS18B20, 0);
        esp_rom_delay_us(60);
        gpio_set_level((gpio_num_t)PIN_SENSOR_DS18B20, 1);
        esp_rom_delay_us(10);
    }
    portEXIT_CRITICAL(&s_onewire_mux);
}

static int ds18b20_read_bit(void)
{
    portENTER_CRITICAL(&s_onewire_mux);
    gpio_set_level((gpio_num_t)PIN_SENSOR_DS18B20, 0);
    esp_rom_delay_us(3);
    gpio_set_level((gpio_num_t)PIN_SENSOR_DS18B20, 1);
    esp_rom_delay_us(10);
    int bit = gpio_get_level((gpio_num_t)PIN_SENSOR_DS18B20);
    esp_rom_delay_us(55);
    portEXIT_CRITICAL(&s_onewire_mux);
    return bit;
}

static void ds18b20_write_byte(uint8_t byte)
{
    for (int i = 0; i < 8; i++) {
        ds18b20_write_bit(byte & 0x01);
        byte >>= 1;
    }
}

static uint8_t ds18b20_read_byte(void)
{
    uint8_t byte = 0;
    for (int i = 0; i < 8; i++) {
        if (ds18b20_read_bit()) {
            byte |= (1 << i);
        }
    }
    return byte;
}

static uint8_t ds18b20_crc8(const uint8_t *data, uint8_t len)
{
    uint8_t crc = 0;
    for (uint8_t i = 0; i < len; i++) {
        uint8_t byte = data[i];
        for (uint8_t j = 0; j < 8; j++) {
            uint8_t mix = (crc ^ byte) & 0x01;
            crc >>= 1;
            if (mix) {
                crc ^= 0x8C;
            }
            byte >>= 1;
        }
    }
    return crc;
}

static void ds18b20_start_conversion(void)
{
    if (ds18b20_reset() == 0) {
        ds18b20_write_byte(0xCC); /* Skip ROM */
        ds18b20_write_byte(0x44); /* Convert T */
    }
}

static bool ds18b20_read_temp(float *out_temp)
{
    if (ds18b20_reset() != 0) {
        return false;
    }

    ds18b20_write_byte(0xCC); /* Skip ROM */
    ds18b20_write_byte(0xBE); /* Read Scratchpad */

    uint8_t sp[9];
    for (int i = 0; i < 9; i++) {
        sp[i] = ds18b20_read_byte();
    }

    if (ds18b20_crc8(sp, 8) != sp[8]) {
        return false; /* Sai mã kiểm tra CRC */
    }

    int16_t raw = (int16_t)((sp[1] << 8) | sp[0]);
    *out_temp = (float)raw / 16.0f;
    return true;
}

/* =========================================================================
 * 4. CẢM BIẾN MỨC KỸ THUẬT SỐ (DIGITAL LEVEL SENSORS - IO5, IO6, IO36)
 * ========================================================================= */
static int read_adc_mv(adc_channel_t chan)
{
    if (!s_adc1_handle) {
        return 0;
    }
    int sum = 0;
    for (int i = 0; i < 16; i++) {
        int raw = 0;
        adc_oneshot_read(s_adc1_handle, chan, &raw);
        sum += raw;
        esp_rom_delay_us(50);
    }
    int raw_val = sum / 16;
    int mv = 0;
    if (s_adc1_cali_enabled && s_adc1_cali_handle) {
        adc_cali_raw_to_voltage(s_adc1_cali_handle, raw_val, &mv);
    } else {
        mv = raw_val * 3100 / 4095;
    }
    return mv;
}

static esp_err_t digital_levels_init(void)
{
    gpio_reset_pin((gpio_num_t)PIN_SENSOR_BALANCE_ALT);
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << PIN_SENSOR_BALANCE_ALT),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    return gpio_config(&io_conf);
}

static void read_digital_levels(bool *ph_inc_empty, bool *ph_dec_empty, bool *balance_empty,
                               int *out_inc_mv, int *out_dec_mv, int *out_bal_mv)
{
    /* Đọc điện áp thực tế từ các kênh ADC1 (0.1V cạn/khô - 0.4V có nước/ngập):
     * 1. Can hóa chất (+pH và -pH) là báo THIẾU/CẠN (LOW LEVEL):
     *    - Không nhúng nước (~0.1V = 100mV) < 250mV => CẠN (empty = true)
     *    - Nhúng nước       (~0.4V = 400mV) >= 250mV => ĐỦ  (empty = false)
     *
     * 2. Bể cân bằng là báo TRÀN NƯỚC (HIGH LEVEL / OVERFLOW):
     *    - Không ngập nước (~0.1V = 100mV) < 250mV => BÌNH THƯỜNG (alert = false)
     *    - Ngập nước/tràn   (~0.4V = 400mV) >= 250mV => TRÀN NƯỚC (HIGH LEVEL, alert = true)
     */
    int mv_inc = read_adc_mv(ADC_CHANNEL_4); /* GPIO 5: Can +pH */
    int mv_dec = read_adc_mv(ADC_CHANNEL_5); /* GPIO 6: Can -pH */
    int mv_bal = read_adc_mv(ADC_CHANNEL_7); /* GPIO 8: Bể cân bằng (ADC1) */

    if (out_inc_mv) *out_inc_mv = mv_inc;
    if (out_dec_mv) *out_dec_mv = mv_dec;
    if (out_bal_mv) *out_bal_mv = mv_bal;

    *ph_inc_empty  = (mv_inc < SENSOR_LEVEL_THRESHOLD_MV);
    *ph_dec_empty  = (mv_dec < SENSOR_LEVEL_THRESHOLD_MV);
    *balance_empty = (mv_bal >= SENSOR_LEVEL_THRESHOLD_MV); /* >= 250mV là TRÀN NƯỚC (HIGH LEVEL) */
}

/* =========================================================================
 * 5. KHỞI TẠO VÀ ĐỌC TẤT CẢ CẢM BIẾN
 * ========================================================================= */
esp_err_t sensors_init(void)
{
    ESP_LOGI(TAG, "Khoi tao toan bo driver cam bien...");

    flow_sensor_init();
    ph_sensor_init();
    ds18b20_init();
    digital_levels_init();

    /* Bắt đầu chu kỳ chuyển đổi nhiệt độ đầu tiên cho DS18B20 */
    ds18b20_start_conversion();

    ESP_LOGI(TAG, "Da khoi tao xong: pH (IO%d), Flow (IO%d), DS18B20 (IO%d), Can (IO%d, IO%d, IO%d)",
             PIN_SENSOR_PH_ADC, PIN_SENSOR_FLOW, PIN_SENSOR_DS18B20,
             PIN_SENSOR_CHEM_PH_INC, PIN_SENSOR_CHEM_PH_DEC, PIN_SENSOR_BALANCE);

    return ESP_OK;
}

esp_err_t sensors_read(sensor_reading_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;

    /* 1. Đọc pH với hệ số bù 1.5x cho DFRobot SEN0161 */
    int adc_mv = 0;
    float sensor_mv = 0.0f;
    float ph = ph_sensor_read_full(&adc_mv, &sensor_mv);

    /* 2. Đọc Nhiệt độ DS18B20 (Đọc kết quả chuyển đổi trước, sau đó phát lệnh chuyển đổi mới) */
    float temp = 0.0f;
    bool temp_ok = ds18b20_read_temp(&temp);
    ds18b20_start_conversion(); /* Kích hoạt lần đo kế tiếp */

    /* 3. Tính toán Lưu lượng nước (Y hệt Arduino: đọc số xung trong 1 giây và reset bộ đếm) */
    portENTER_CRITICAL(&s_flow_mux);
    uint32_t pulses = s_flow_pulse_counter;
    s_flow_pulse_counter = 0; /* Reset về 0 mỗi giây như Arduino */
    portEXIT_CRITICAL(&s_flow_mux);

    int64_t now_us = esp_timer_get_time();
    int64_t dt_us = now_us - s_last_flow_time_us;
    if (dt_us <= 0) dt_us = 1000000;
    float dt_sec = (float)dt_us / 1000000.0f;
    s_last_flow_time_us = now_us;

    /* Tần số xung (Hz) */
    float frequency = (float)pulses / dt_sec;

    /* Lưu lượng tức thời (L/min) = Hz / 7.5 */
    float flow = frequency / FLOW_CALIBRATION_FACTOR;
    if (flow < 0.0f) flow = 0.0f;

    /* Tổng lượng nước tích lũy (Lít): 450 xung / Lít */
    static float s_total_flow_liters = 0.0f;
    s_total_flow_liters += (float)pulses / 450.0f;

    /* 4. Đọc cảm biến phao mức nước */
    bool ph_inc_empty = false;
    bool ph_dec_empty = false;
    bool balance_empty = false;
    int ph_inc_mv = 0, ph_dec_mv = 0, balance_mv = 0;
    read_digital_levels(&ph_inc_empty, &ph_dec_empty, &balance_empty, &ph_inc_mv, &ph_dec_mv, &balance_mv);

    /* Cập nhật vào cấu trúc trả về */
    portENTER_CRITICAL(&s_sensors_mux);
    out->ph = ph;
    out->ph_sensor_mv = sensor_mv;
    out->ph_adc_mv = adc_mv;
    if (temp_ok && temp > -20.0f && temp < 85.0f) {
        out->temp = temp;
        out->temp_valid = true;
    } else {
        out->temp = s_cached_data.temp; /* Giữ giá trị hợp lệ trước đó */
        out->temp_valid = false;
    }
    out->flow = flow;
    out->flow_pulses = pulses; /* Số xung/giây như Pulse: X của Arduino */
    out->total_liters = s_total_flow_liters;
    out->ph_inc_mv = ph_inc_mv;
    out->ph_dec_mv = ph_dec_mv;
    out->balance_mv = balance_mv;
    out->ph_inc_empty = ph_inc_empty;
    out->ph_dec_empty = ph_dec_empty;
    out->balance_empty = balance_empty;
    out->no_flow = (flow < 0.5f);

    /* Lưu vào bản sao cache */
    s_cached_data = *out;
    portEXIT_CRITICAL(&s_sensors_mux);

    return ESP_OK;
}

void sensors_get_cached(sensor_reading_t *out)
{
    if (!out) return;
    portENTER_CRITICAL(&s_sensors_mux);
    *out = s_cached_data;
    portEXIT_CRITICAL(&s_sensors_mux);
}
