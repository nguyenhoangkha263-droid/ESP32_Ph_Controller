#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * KHAI BÁO CHÂN GPIO CẢM BIẾN (ESP32-S3)
 * ========================================================================= */
#define PIN_SENSOR_PH_ADC      4   /* ADC1_CH3: Cảm biến pH (Analog) */
#define PIN_SENSOR_CHEM_PH_INC 5   /* ADC1_CH4: Cảm biến mức can hóa chất +pH (Analog: ~0.1V cạn, ~0.4V có nước) */
#define PIN_SENSOR_CHEM_PH_DEC 6   /* ADC1_CH5: Cảm biến mức can hóa chất -pH (Analog: ~0.1V cạn, ~0.4V có nước) */
#define PIN_SENSOR_BALANCE     8   /* ADC1_CH7: Cảm biến mức bể cân bằng (ADC1) */
#define PIN_SENSOR_BALANCE_ALT 36  /* GPIO 36: Chân phụ kỹ thuật số dự phòng */
#define PIN_SENSOR_FLOW        40  /* Digital (Interrupt): Cảm biến xung lưu lượng */
#define PIN_SENSOR_DS18B20     47  /* 1-Wire: Cảm biến nhiệt độ DS18B20 */

/* =========================================================================
 * HẰNG SỐ HIỆU CHUẨN (CALIBRATION CONSTANTS)
 * ========================================================================= */
/* =========================================================================
 * HẰNG SỐ HIỆU CHUẨN pH TUYẾN TÍNH 2 ĐIỂM (DFRobot SEN0161)
 * ========================================================================= */
/* Dữ liệu thực nghiệm đo từ 2 dung dịch chuẩn:
 * - Điểm 1: pH 4.01 tại V_sensor = 1570.5f mV (V_adc = 1047 mV)
 * - Điểm 2: pH 9.18 tại V_sensor = 1987.5f mV (V_adc = 1325 mV)
 * Hệ số góc Slope = (9.18 - 4.01) / (1987.5 - 1570.5) = 5.17 / 417.0 ≈ 0.012398f pH/mV
 * Công thức: pH = 4.01 + Slope * (V_sensor - 1570.5) + Offset
 */
#define PH_CALI_POINT1_PH       4.01f
#define PH_CALI_POINT1_MV       1570.5f  /* Dien ap sensor o dung dich pH 4.01 (mV) */
#define PH_CALI_POINT2_PH       9.18f
#define PH_CALI_POINT2_MV       1987.5f  /* Dien ap sensor o dung dich pH 9.18 (mV) */

#define PH_CALI_SLOPE           ((PH_CALI_POINT2_PH - PH_CALI_POINT1_PH) / (PH_CALI_POINT2_MV - PH_CALI_POINT1_MV))
#define PH_CALI_OFFSET          0.00f    /* Vi chinh tinh them (neu can) */
#define PH_DIVIDER_RATIO        1.5f     /* He so cau phan ap 10k/20k */

/* Cảm biến lưu lượng (YF-S201 hoặc tương đương):
 * F (Hz) = 7.5 * Q (L/min)  =>  Q = F / 7.5
 */
#define FLOW_CALIBRATION_FACTOR 7.5f

/* Ngưỡng điện áp phân biệt CẠN vs CÓ NƯỚC (mV):
 * - Đo thực tế VOM không nhúng nước (CẠN): xấp xỉ 0.1V (100 mV)
 * - Đo thực tế VOM nhúng nước (CÓ NƯỚC):   xấp xỉ 0.4V (400 mV)
 * -> Ngưỡng chọn ở giữa: 250 mV (0.25V)
 *    Dưới 250 mV = CẠN
 *    Trên 250 mV = CÓ NƯỚC
 */
#define SENSOR_LEVEL_THRESHOLD_MV 150

/* Cấu trúc dữ liệu trạng thái cảm biến */
typedef struct {
    float ph;               /* Giá trị pH: 0.00 .. 14.00 */
    float ph_sensor_mv;     /* Điện áp cảm biến pH sau khi bù phân áp 1.5x (mV) */
    int ph_adc_mv;          /* Điện áp đo được tại chân IO4 (mV) */
    float temp;             /* Nhiệt độ nước: 0.0 .. 99.9 °C */
    float flow;             /* Lưu lượng nước: 0.0 .. 99.9 L/min */
    uint32_t flow_pulses;   /* Tổng số xung đếm được */
    float total_liters;     /* Tổng thể tích nước tích lũy (Lít) */
    int ph_inc_mv;          /* Điện áp đo được can +pH (mV) */
    int ph_dec_mv;          /* Điện áp đo được can -pH (mV) */
    int balance_mv;         /* Điện áp đo được bể cân bằng (mV) */
    bool ph_inc_empty;      /* True nếu can hóa chất +pH bị cạn */
    bool ph_dec_empty;      /* True nếu can hóa chất -pH bị cạn */
    bool balance_empty;     /* True nếu bể cân bằng bị cạn nước */
    bool no_flow;           /* True nếu không có lưu lượng nước */
    bool temp_valid;        /* True nếu cảm biến DS18B20 phản hồi tốt */
} sensor_reading_t;

/* Khởi tạo toàn bộ driver cảm biến */
esp_err_t sensors_init(void);

/* Thông báo trạng thái của 3 bơm (tuần hoàn, +pH, -pH) để chống nhiễu điện từ ADC */
void sensors_notify_pumps_state(bool pump_circ, bool pump_inc, bool pump_dec);

/* Kiểm tra bơm có đang chạy hoặc vừa dừng chưa đủ 1 giây hay không */
bool sensors_pumps_busy(void);

/* Đọc dữ liệu thực tế từ các cảm biến */
esp_err_t sensors_read(sensor_reading_t *out);

/* Lấy bản chụp dữ liệu đọc gần nhất (nhanh, an toàn đa luồng) */
void sensors_get_cached(sensor_reading_t *out);

#ifdef __cplusplus
}
#endif
