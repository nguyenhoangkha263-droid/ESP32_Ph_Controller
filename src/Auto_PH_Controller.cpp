#include "Auto_PH_Controller.h"
#include "sensors.h"
#include "ui_assets.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "AUTO_PH";
#define AUTO_PH_NVS_NS "auto_ph"

/* Khai bao cac ham duoc cung cap boi main.c */
extern "C" {
    void app_toggle_set(int i, bool on);
    int app_get_setpoint(void);
    void app_go_home(void);
}

/* Biến trạng thái nội bộ */
static bool s_enabled = false;
static auto_ph_state_t s_state = AUTO_PH_STATE_IDLE;
static int64_t s_state_start_us = 0;
static int s_state_duration_sec = 0;
static int s_active_pump = -1;
static int s_cycle_count = 0;
static int s_total_dose_sec = 0;
static const char *s_err_msg = "";

static portMUX_TYPE s_cfg_mux = portMUX_INITIALIZER_UNLOCKED;

/* Cấu hình tham số Auto pH có thể điều chỉnh qua Web UI */
static auto_ph_config_t s_cfg = {
    .dose_inc_sec = 4,        /* 1 .. 15s (độ phân giải 1s) */
    .dose_dec_sec = 4,        /* 1 .. 15s (độ phân giải 1s) */
    .mix_sec = 120,           /* 60 .. 180s (độ phân giải 10s) */
    .stop_deadband = 0.20f,   /* 0.10 .. 0.30 (độ phân giải 0.01) */
    .restart_deadband = 0.30f /* 0.15 .. 0.35 (độ phân giải 0.01) */
};

void auto_ph_load_config(void)
{
    nvs_handle_t h;
    if (nvs_open(AUTO_PH_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        int16_t v = 0;
        portENTER_CRITICAL(&s_cfg_mux);
        if (nvs_get_i16(h, "dose_inc", &v) == ESP_OK && v >= 1 && v <= 15) {
            s_cfg.dose_inc_sec = v;
        }
        if (nvs_get_i16(h, "dose_dec", &v) == ESP_OK && v >= 1 && v <= 15) {
            s_cfg.dose_dec_sec = v;
        }
        if (nvs_get_i16(h, "mix", &v) == ESP_OK && v >= 60 && v <= 180) {
            s_cfg.mix_sec = v;
        }
        if (nvs_get_i16(h, "stop_x100", &v) == ESP_OK && v >= 10 && v <= 30) {
            s_cfg.stop_deadband = (float)v / 100.0f;
        }
        if (nvs_get_i16(h, "rst_x100", &v) == ESP_OK && v >= 15 && v <= 35) {
            s_cfg.restart_deadband = (float)v / 100.0f;
        }
        portEXIT_CRITICAL(&s_cfg_mux);
        nvs_close(h);
        ESP_LOGI(TAG, "Da load cau hinh tu NVS: inc=%ds, dec=%ds, mix=%ds, stop=±%.2f, rst=±%.2f",
                 s_cfg.dose_inc_sec, s_cfg.dose_dec_sec, s_cfg.mix_sec,
                 s_cfg.stop_deadband, s_cfg.restart_deadband);
    }
}

void auto_ph_save_config(void)
{
    nvs_handle_t h;
    if (nvs_open(AUTO_PH_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        portENTER_CRITICAL(&s_cfg_mux);
        auto_ph_config_t cfg_copy = s_cfg;
        portEXIT_CRITICAL(&s_cfg_mux);

        nvs_set_i16(h, "dose_inc", (int16_t)cfg_copy.dose_inc_sec);
        nvs_set_i16(h, "dose_dec", (int16_t)cfg_copy.dose_dec_sec);
        nvs_set_i16(h, "mix", (int16_t)cfg_copy.mix_sec);
        nvs_set_i16(h, "stop_x100", (int16_t)roundf(cfg_copy.stop_deadband * 100.0f));
        nvs_set_i16(h, "rst_x100", (int16_t)roundf(cfg_copy.restart_deadband * 100.0f));
        nvs_commit(h);
        nvs_close(h);
        ESP_LOGI(TAG, "Da luu cau hinh vao NVS: inc=%ds, dec=%ds, mix=%ds, stop=±%.2f, rst=±%.2f",
                 cfg_copy.dose_inc_sec, cfg_copy.dose_dec_sec, cfg_copy.mix_sec,
                 cfg_copy.stop_deadband, cfg_copy.restart_deadband);
    }
}

void auto_ph_get_config(auto_ph_config_t *out_cfg)
{
    if (out_cfg) {
        portENTER_CRITICAL(&s_cfg_mux);
        *out_cfg = s_cfg;
        portEXIT_CRITICAL(&s_cfg_mux);
    }
}

bool auto_ph_set_config(const auto_ph_config_t *new_cfg)
{
    if (!new_cfg) return false;

    /* Kiem tra rang buoc gia tri */
    int inc = new_cfg->dose_inc_sec;
    int dec = new_cfg->dose_dec_sec;
    int mix = new_cfg->mix_sec;
    float stop_db = new_cfg->stop_deadband;
    float rst_db = new_cfg->restart_deadband;

    portENTER_CRITICAL(&s_cfg_mux);
    if (inc >= 1 && inc <= 15) s_cfg.dose_inc_sec = inc;
    if (dec >= 1 && dec <= 15) s_cfg.dose_dec_sec = dec;
    if (mix >= 60 && mix <= 180) {
        int rounded = ((mix + 5) / 10) * 10;
        if (rounded < 60) rounded = 60;
        if (rounded > 180) rounded = 180;
        s_cfg.mix_sec = rounded;
    }
    if (stop_db >= 0.095f && stop_db <= 0.305f) s_cfg.stop_deadband = roundf(stop_db * 100.0f) / 100.0f;
    if (rst_db >= 0.145f && rst_db <= 0.355f) s_cfg.restart_deadband = roundf(rst_db * 100.0f) / 100.0f;
    portEXIT_CRITICAL(&s_cfg_mux);

    auto_ph_save_config();
    return true;
}

static void stop_all_pumps(void)
{
    ESP_LOGI(TAG, "Dung tat ca cac bom!");
    app_toggle_set(UI_TOG_PUMP_INC, false);
    app_toggle_set(UI_TOG_PUMP_DEC, false);
    app_toggle_set(UI_TOG_PUMP_CIRC, false);
    s_active_pump = -1;
}

static void stop_chemical_pumps(void)
{
    app_toggle_set(UI_TOG_PUMP_INC, false);
    app_toggle_set(UI_TOG_PUMP_DEC, false);
    s_active_pump = -1;
}

static const char *state_to_str(auto_ph_state_t st)
{
    switch (st) {
    case AUTO_PH_STATE_IDLE:      return "IDLE";
    case AUTO_PH_STATE_COUNTDOWN: return "COUNTDOWN";
    case AUTO_PH_STATE_DOSING:    return "DOSING";
    case AUTO_PH_STATE_MIXING:    return "MIXING";
    case AUTO_PH_STATE_SETTLING:  return "SETTLING";
    case AUTO_PH_STATE_COMPLETED: return "COMPLETED";
    case AUTO_PH_STATE_ERROR:     return "ERROR";
    default:                      return "UNKNOWN";
    }
}

static void switch_state(auto_ph_state_t next_state, int duration_sec)
{
    s_state = next_state;
    s_state_duration_sec = duration_sec;
    s_state_start_us = esp_timer_get_time();
    ESP_LOGI(TAG, "Chuyen trang thai -> %s (thoi gian: %d giay, chu ky: %d)",
             state_to_str(s_state), s_state_duration_sec, s_cycle_count);
}

void auto_ph_init(void)
{
    auto_ph_load_config();
    s_enabled = false;
    s_state = AUTO_PH_STATE_IDLE;
    s_state_start_us = 0;
    s_state_duration_sec = 0;
    s_active_pump = -1;
    s_cycle_count = 0;
    s_total_dose_sec = 0;
    s_err_msg = "";
    ESP_LOGI(TAG, "Module Auto pH Controller da khoi tao.");
}

void auto_ph_enable(bool en)
{
    if (s_enabled == en) {
        return;
    }
    s_enabled = en;
    if (s_enabled) {
        s_cycle_count = 0;
        s_total_dose_sec = 0;
        s_err_msg = "";
        ESP_LOGI(TAG, "KICH HOAT che do Auto pH Balance. Bat sang den vang. Bat dau dem nguoc %ds.", AUTO_PH_COUNTDOWN_SEC);
        /* Bat den vang, tat den xanh va den do */
        app_toggle_set(UI_TOG_LIGHT_YELLOW, true);
        app_toggle_set(UI_TOG_LIGHT_GREEN, false);
        app_toggle_set(UI_TOG_LIGHT_RED, false);
        switch_state(AUTO_PH_STATE_COUNTDOWN, AUTO_PH_COUNTDOWN_SEC);
    } else {
        ESP_LOGI(TAG, "TAT che do Auto pH Balance. Tat toan bo bom va tat den vang.");
        stop_all_pumps();
        app_toggle_set(UI_TOG_LIGHT_YELLOW, false);
        s_state = AUTO_PH_STATE_IDLE;
        s_state_duration_sec = 0;
    }
}

bool auto_ph_is_enabled(void)
{
    return s_enabled;
}

void auto_ph_notify_setpoint_changed(void)
{
    if (!s_enabled) {
        return;
    }
    ESP_LOGI(TAG, "Phat hien Setpoint thay doi! Reset chu ky va dem nguoc lai %ds.", AUTO_PH_COUNTDOWN_SEC);
    stop_chemical_pumps();
    s_cycle_count = 0;
    s_total_dose_sec = 0;
    s_err_msg = "";
    /* Bat den vang */
    app_toggle_set(UI_TOG_LIGHT_YELLOW, true);
    app_toggle_set(UI_TOG_LIGHT_GREEN, false);
    app_toggle_set(UI_TOG_LIGHT_RED, false);
    switch_state(AUTO_PH_STATE_COUNTDOWN, AUTO_PH_COUNTDOWN_SEC);
}

void auto_ph_loop(void)
{
    if (!s_enabled) {
        return;
    }

    sensor_reading_t s;
    sensors_get_cached(&s);

    /* 1. Kiem tra tinh hop le cua cam bien pH (an toan tuyet doi) */
    if (s.ph < 0.0f || s.ph > 14.0f) {
        ESP_LOGE(TAG, "Loi cam bien: Gia tri pH ngoai khoang hop le (%.2f)! Dung toan bo bom.", s.ph);
        stop_all_pumps();
        app_toggle_set(UI_TOG_LIGHT_YELLOW, false);
        app_toggle_set(UI_TOG_LIGHT_RED, true);
        s_err_msg = "pH Sensor Error";
        s_state = AUTO_PH_STATE_ERROR;
        return;
    }

    /* 2. Tinh toan thoi gian da troi qua */
    int64_t now_us = esp_timer_get_time();
    int elapsed_sec = (int)((now_us - s_state_start_us) / 1000000ULL);
    int remaining_sec = s_state_duration_sec - elapsed_sec;
    if (remaining_sec < 0) remaining_sec = 0;

    float sp = (float)app_get_setpoint() / 100.0f;
    /* Nguong dung bom khi dang cham: Setpoint ± 0.20 (vd 7.0 thi 6.80 .. 7.20 la dung) */
    float stop_upper = sp + AUTO_PH_STOP_DEADBAND;
    float stop_lower = sp - AUTO_PH_STOP_DEADBAND;

    /* 3. State Machine non-blocking */
    switch (s_state) {
    case AUTO_PH_STATE_COUNTDOWN:
        if (elapsed_sec >= s_state_duration_sec) {
            /* Het 30s dem nguoc, danh gia pH va quyet dinh co can bom hay khong */
            ESP_LOGI(TAG, "Het 30s dem nguoc: pH hien tai = %.2f (Muc tieu: %.2f, Dai dung bom: [%.2f .. %.2f])",
                     s.ph, sp, stop_lower, stop_upper);

            if (s.ph > stop_upper) {
                if (s.ph_dec_empty) {
                    ESP_LOGE(TAG, "Can hoa chat -pH bi can! Dung toan bo bom.");
                    stop_all_pumps();
                    app_toggle_set(UI_TOG_LIGHT_YELLOW, false);
                    app_toggle_set(UI_TOG_LIGHT_RED, true);
                    s_err_msg = "Can -pH Rong!";
                    s_state = AUTO_PH_STATE_ERROR;
                    return;
                }
                /* Bat den vang, bat bom tuan hoan + bom pH- trong 5s */
                ESP_LOGI(TAG, "pH = %.2f > %.2f -> Chay bom tuan hoan + bom pH- (5s)", s.ph, stop_upper);
                app_toggle_set(UI_TOG_LIGHT_YELLOW, true);
                app_toggle_set(UI_TOG_PUMP_CIRC, true);
                app_toggle_set(UI_TOG_PUMP_DEC, true);
                app_toggle_set(UI_TOG_PUMP_INC, false);
                s_active_pump = UI_TOG_PUMP_DEC;
                switch_state(AUTO_PH_STATE_DOSING, AUTO_PH_MIN_DOSE_SEC);
            } else if (s.ph < stop_lower) {
                if (s.ph_inc_empty) {
                    ESP_LOGE(TAG, "Can hoa chat +pH bi can! Dung toan bo bom.");
                    stop_all_pumps();
                    app_toggle_set(UI_TOG_LIGHT_YELLOW, false);
                    app_toggle_set(UI_TOG_LIGHT_RED, true);
                    s_err_msg = "Can +pH Rong!";
                    s_state = AUTO_PH_STATE_ERROR;
                    return;
                }
                /* Bat den vang, bat bom tuan hoan + bom pH+ trong 5s */
                ESP_LOGI(TAG, "pH = %.2f < %.2f -> Chay bom tuan hoan + bom pH+ (5s)", s.ph, stop_lower);
                app_toggle_set(UI_TOG_LIGHT_YELLOW, true);
                app_toggle_set(UI_TOG_PUMP_CIRC, true);
                app_toggle_set(UI_TOG_PUMP_INC, true);
                app_toggle_set(UI_TOG_PUMP_DEC, false);
                s_active_pump = UI_TOG_PUMP_INC;
                switch_state(AUTO_PH_STATE_DOSING, AUTO_PH_MIN_DOSE_SEC);
            } else {
                /* Do pH da dat chuan ngay tu dau! Dung bom, sang den xanh, thoat ra Home */
                ESP_LOGI(TAG, "Do pH da dat chuan: %.2f! Dung toan bo bom, tat den vang, sang den xanh, thoat ra Home.", s.ph);
                stop_all_pumps();
                app_toggle_set(UI_TOG_LIGHT_YELLOW, false);
                app_toggle_set(UI_TOG_LIGHT_GREEN, true);
                app_toggle_set(UI_TOG_LIGHT_RED, false);
                switch_state(AUTO_PH_STATE_COMPLETED, 0);
                app_go_home();
            }
        }
        break;

    case AUTO_PH_STATE_DOSING:
        /* Kiem tra an toan giua luc dang bom */
        if ((s_active_pump == UI_TOG_PUMP_INC && s.ph_inc_empty) ||
            (s_active_pump == UI_TOG_PUMP_DEC && s.ph_dec_empty)) {
            ESP_LOGE(TAG, "Phat hien het hoa chat trong luc dang bom! Dung khan cap.");
            stop_all_pumps();
            app_toggle_set(UI_TOG_LIGHT_YELLOW, false);
            app_toggle_set(UI_TOG_LIGHT_RED, true);
            s_err_msg = "Can hoa chat bi can!";
            s_state = AUTO_PH_STATE_ERROR;
            return;
        }

        if (elapsed_sec >= s_state_duration_sec) {
            /* Het 5s bom hoa chat: dung bom hoa chat, tiep tuc chay bom tuan hoan 1 phut (60s) de quay nuoc */
            ESP_LOGI(TAG, "Het 5s bom hoa chat. Dung bom hoa chat, tiep tuc chay bom tuan hoan 1 phut (60s) de quậy nước.");
            stop_chemical_pumps();
            app_toggle_set(UI_TOG_PUMP_CIRC, true); /* Bơm tuần hoàn tiếp tục chạy */
            s_total_dose_sec += AUTO_PH_MIN_DOSE_SEC;
            s_cycle_count++;
            switch_state(AUTO_PH_STATE_MIXING, AUTO_PH_MIX_SEC);
        }
        break;

    case AUTO_PH_STATE_MIXING:
        if (elapsed_sec >= s_state_duration_sec) {
            /* Het 1 phut (60s) quay nuoc tron hoa chat bang bom tuan hoan:
             * Dung bom tuan hoan 5 giay de nuoc yen tinh roi moi do pH */
            ESP_LOGI(TAG, "Het 1 phut tron hoa chat. Dung bom tuan hoan 5s de nuoc yen tinh truoc khi do pH.");
            stop_all_pumps();
            switch_state(AUTO_PH_STATE_SETTLING, AUTO_PH_SETTLE_SEC);
        }
        break;

    case AUTO_PH_STATE_SETTLING:
        if (elapsed_sec >= s_state_duration_sec) {
            /* Het 5 giay dung bom: Doc do pH yen tinh, chinh xac khong nhiễu va so sanh */
            ESP_LOGI(TAG, "Het 5s dung bom: Do pH yen tinh = %.2f (Muc tieu: %.2f, Dai dung bom: [%.2f .. %.2f])",
                     s.ph, sp, stop_lower, stop_upper);

            /* Kiem tra gioi han an toan */
            if (s_cycle_count >= AUTO_PH_MAX_CYCLES || s_total_dose_sec >= AUTO_PH_MAX_TOTAL_DOSE_SEC) {
                ESP_LOGW(TAG, "Dat gioi han an toan so chu ky (%d)! Dung bom.", s_cycle_count);
                stop_all_pumps();
                app_toggle_set(UI_TOG_LIGHT_YELLOW, false);
                app_toggle_set(UI_TOG_LIGHT_GREEN, true);
                s_err_msg = "Dat gioi han châm!";
                switch_state(AUTO_PH_STATE_COMPLETED, 0);
                app_go_home();
                return;
            }

            if (s.ph > stop_upper) {
                if (s.ph_dec_empty) {
                    stop_all_pumps();
                    app_toggle_set(UI_TOG_LIGHT_YELLOW, false);
                    app_toggle_set(UI_TOG_LIGHT_RED, true);
                    s_err_msg = "Can -pH Rong!";
                    s_state = AUTO_PH_STATE_ERROR;
                    return;
                }
                /* Tiep tuc bom 5s va bom tuan hoan de quay nuoc 1 phut */
                ESP_LOGI(TAG, "pH = %.2f van > %.2f -> Tiep tuc bom pH- (5s) va quay nuoc 1 phut", s.ph, stop_upper);
                app_toggle_set(UI_TOG_LIGHT_YELLOW, true);
                app_toggle_set(UI_TOG_PUMP_CIRC, true);
                app_toggle_set(UI_TOG_PUMP_DEC, true);
                app_toggle_set(UI_TOG_PUMP_INC, false);
                s_active_pump = UI_TOG_PUMP_DEC;
                switch_state(AUTO_PH_STATE_DOSING, AUTO_PH_MIN_DOSE_SEC);
            } else if (s.ph < stop_lower) {
                if (s.ph_inc_empty) {
                    stop_all_pumps();
                    app_toggle_set(UI_TOG_LIGHT_YELLOW, false);
                    app_toggle_set(UI_TOG_LIGHT_RED, true);
                    s_err_msg = "Can +pH Rong!";
                    s_state = AUTO_PH_STATE_ERROR;
                    return;
                }
                /* Tiep tuc bom 5s va bom tuan hoan de quay nuoc 1 phut */
                ESP_LOGI(TAG, "pH = %.2f van < %.2f -> Tiep tuc bom pH+ (5s) va quay nuoc 1 phut", s.ph, stop_lower);
                app_toggle_set(UI_TOG_LIGHT_YELLOW, true);
                app_toggle_set(UI_TOG_PUMP_CIRC, true);
                app_toggle_set(UI_TOG_PUMP_INC, true);
                app_toggle_set(UI_TOG_PUMP_DEC, false);
                s_active_pump = UI_TOG_PUMP_INC;
                switch_state(AUTO_PH_STATE_DOSING, AUTO_PH_MIN_DOSE_SEC);
            } else {
                /* Den khi do pH dat chuan thi moi dung bom va thoat ra home va cho sang den xanh! */
                ESP_LOGI(TAG, "Do pH da dat chuan: %.2f! Dung toan bo bom, tat den vang, sang den xanh, thoat ra Home.", s.ph);
                stop_all_pumps();
                app_toggle_set(UI_TOG_LIGHT_YELLOW, false);
                app_toggle_set(UI_TOG_LIGHT_GREEN, true);
                app_toggle_set(UI_TOG_LIGHT_RED, false);
                switch_state(AUTO_PH_STATE_COMPLETED, 0);
                app_go_home();
            }
        }
        break;

    case AUTO_PH_STATE_COMPLETED:
        /* Sau khi da hoan thanh va ve Home:
         * Chi khi nao do lech thuc su lon hon ±0.30 thi moi khoi dong can bang tiep!
         * Do lech nhe <= 0.25 (vd 7.21 hay 7.25 khi set 7.0) hoan toan duoc bo qua,
         * tranh hien tuong bom vua dung lai lap tuc bi bat lai. */
        {
            float restart_upper = sp + AUTO_PH_RESTART_DEADBAND; /* vd 7.0 + 0.30 = 7.30 */
            float restart_lower = sp - AUTO_PH_RESTART_DEADBAND; /* vd 7.0 - 0.30 = 6.70 */

            if (s.ph > restart_upper || s.ph < restart_lower) {
                ESP_LOGI(TAG, "pH = %.2f vuot nguong lech (> 0.30 so voi %.2f). Khoi dong chu ky can bang moi.",
                         s.ph, sp);
                s_cycle_count = 0;
                app_toggle_set(UI_TOG_LIGHT_YELLOW, true);
                app_toggle_set(UI_TOG_LIGHT_GREEN, false);
                switch_state(AUTO_PH_STATE_COUNTDOWN, AUTO_PH_COUNTDOWN_SEC);
            }
        }
        break;

    case AUTO_PH_STATE_ERROR:
    case AUTO_PH_STATE_IDLE:
    default:
        break;
    }
}

void auto_ph_get_info(auto_ph_info_t *out_info)
{
    if (!out_info) return;

    sensor_reading_t s;
    sensors_get_cached(&s);

    int64_t now_us = esp_timer_get_time();
    int elapsed_sec = (int)((now_us - s_state_start_us) / 1000000ULL);
    int remaining_sec = s_state_duration_sec - elapsed_sec;
    if (remaining_sec < 0) remaining_sec = 0;

    out_info->enabled = s_enabled;
    out_info->state = s_state;
    out_info->timer_sec = remaining_sec;
    out_info->active_dose_pump = s_active_pump;
    out_info->cycle_count = s_cycle_count;
    out_info->target_ph = (float)app_get_setpoint() / 100.0f;
    out_info->current_ph = s.ph;
    out_info->current_temp = s.temp;
    out_info->state_str = state_to_str(s_state);
    out_info->err_msg = s_err_msg;
}
