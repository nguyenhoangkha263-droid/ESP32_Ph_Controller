#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * THÔNG SỐ CẤU HÌNH TẬP TRUNG (CONFIGURATION CONSTANTS)
 * Dễ dàng tinh chỉnh theo đặc tính thực tế của hồ bơi
 * ========================================================================= */
#define AUTO_PH_DEFAULT_SETPOINT     7.50f  /* pH mục tiêu mặc định */
#define AUTO_PH_STOP_DEADBAND        0.20f  /* Dải dừng bơm: Setpoint ± 0.20 (vd set 7.0 thì rơi vào 6.80 .. 7.20 là dừng) */
#define AUTO_PH_RESTART_DEADBAND     0.30f  /* Ngưỡng kích hoạt lại sau khi đã dừng: Chỉ khi lệch hơn ±0.30 mới bơm tiếp (lệch 0.25 bỏ qua) */
#define AUTO_PH_DEADBAND             AUTO_PH_STOP_DEADBAND
#define AUTO_PH_COUNTDOWN_SEC        10     /* Thời gian đếm ngược sau khi set/bật (giây) */
#define AUTO_PH_MIN_DOSE_SEC         4      /* Thời gian châm hóa chất mỗi chu kỳ (giây) */
#define AUTO_PH_MIX_SEC              120     /* Thời gian chạy bơm tuần hoàn trộn hóa chất (1 phút = 60s) */
#define AUTO_PH_SETTLE_SEC           5      /* Thời gian bơm tuần hoàn DỪNG trước khi đo pH (5s) */
#define AUTO_PH_MAX_CYCLES           100     /* Giới hạn số chu kỳ châm liên tục để chống quá liều */
#define AUTO_PH_MAX_TOTAL_DOSE_SEC   120    /* Giới hạn tổng thời gian châm hóa chất (giây) */

/* Trạng thái chu trình Auto pH (State Machine) */
typedef enum {
    AUTO_PH_STATE_IDLE = 0,       /* Chưa bật hoặc đang tạm dừng */
    AUTO_PH_STATE_COUNTDOWN,      /* Đang đếm ngược 30s trước khi bắt đầu chu trình */
    AUTO_PH_STATE_DOSING,         /* Đang châm hóa chất 5s + bơm tuần hoàn */
    AUTO_PH_STATE_MIXING,         /* Đang trộn hóa chất 60s bằng bơm tuần hoàn */
    AUTO_PH_STATE_SETTLING,       /* Bơm tuần hoàn DỪNG 5s để nước yên tĩnh trước khi đo pH */
    AUTO_PH_STATE_COMPLETED,      /* Đã đạt ngưỡng pH an toàn -> đèn xanh, về Home */
    AUTO_PH_STATE_ERROR           /* Phát hiện lỗi (cảm biến lỗi, cạn hóa chất) */
} auto_ph_state_t;

/* Cấu hình các tham số Auto pH tinh chỉnh được */
typedef struct {
    int dose_inc_sec;             /* Thời gian bơm pH+ (1 .. 15s, mặc định 4s, độ phân giải 1s) */
    int dose_dec_sec;             /* Thời gian bơm pH- (1 .. 15s, mặc định 4s, độ phân giải 1s) */
    int mix_sec;                  /* Thời gian chạy bơm tuần hoàn (60 .. 180s, mặc định 120s, độ phân giải 10s) */
    float stop_deadband;          /* Dải dừng bơm: Setpoint ± (0.10 .. 0.30, mặc định 0.20, độ phân giải 0.01) */
    float restart_deadband;       /* Ngưỡng kích hoạt lại sau khi đã dừng (0.15 .. 0.35, mặc định 0.30, độ phân giải 0.01) */
} auto_ph_config_t;

/* Cấu trúc thông tin trạng thái Auto pH để gửi Web UI & TFT */
typedef struct {
    bool enabled;                 /* Đang Bật/Tắt chế độ Auto */
    auto_ph_state_t state;        /* Trạng thái chu trình hiện tại */
    int timer_sec;                /* Thời gian còn lại của bước hiện tại (giây) */
    int active_dose_pump;         /* -1: không bơm, 1: Bơm pH+, 2: Bơm pH- */
    int cycle_count;              /* Số chu kỳ đã thực hiện */
    float target_ph;              /* pH mục tiêu hiện tại */
    float current_ph;             /* pH hiện tại đọc từ cảm biến */
    float current_temp;           /* Nhiệt độ nước hiện tại */
    const char *state_str;        /* Chuỗi mô tả trạng thái (VD: "DOSING", "MIXING") */
    const char *err_msg;          /* Thông báo lỗi nếu có */
    auto_ph_config_t cfg;         /* Cấu hình thông số hiện tại */
} auto_ph_info_t;

/* Khởi tạo module Auto pH Controller */
void auto_ph_init(void);

/* Vòng lặp điều khiển phi đồng bộ (Non-blocking), gọi liên tục trong main task loop */
void auto_ph_loop(void);

/* Bật hoặc Tắt chế độ Auto pH */
void auto_ph_enable(bool en);

/* Kiểm tra Auto pH có đang được bật hay không */
bool auto_ph_is_enabled(void);

/* Lấy cấu hình tham số Auto pH hiện tại */
void auto_ph_get_config(auto_ph_config_t *out_cfg);

/* Cài đặt cấu hình tham số Auto pH mới (lưu NVS) */
bool auto_ph_set_config(const auto_ph_config_t *new_cfg);

/* Thông báo khi Setpoint thay đổi để reset bộ đếm về COUNTDOWN 30s */
void auto_ph_notify_setpoint_changed(void);

/* Lấy bản chụp thông tin trạng thái (Thread-safe) phục vụ Web API và hiển thị */
void auto_ph_get_info(auto_ph_info_t *out_info);

#ifdef __cplusplus
}
#endif
