/* Lop ket noi giua task chinh (UI/GPIO) va mang (Wi-Fi + Web/API).
 * - Task chinh: net_start(), net_publish(), net_poll_cmd()
 * - Web/API (task HTTP): net_get_state(), net_post_cmd()
 * Web khong bao gio cham vao TFT/GPIO truc tiep: chi gui lenh qua hang doi. */
#pragma once

#include <stdbool.h>

/* So thiet bi, thu tu trung voi UI_TOG_*: 0 bom tuan hoan, 1 bom pH+, 2 bom pH-, 3 coi,
 * 4 den do, 5 den xanh, 6 den vang */
#define NET_DEV_COUNT 7

typedef struct {
    bool tog[NET_DEV_COUNT];
    float ph, temp, flow;
    bool ph_inc_empty;
    bool ph_dec_empty;
    bool balance_empty;
    bool no_flow;
    int setpoint; /* pH set point x100 */
    int alert;    /* canh bao dang hien tren TFT: 0..5, -1 = khong */
    int measure;  /* giay con lai khi TFT dang do pH, -1 = khong */
    bool setup_done; /* True neu da bam READY qua man hinh Sensor Setup */
    /* Thong tin Auto pH Controller */
    bool auto_enabled;
    int auto_state;
    int auto_timer_sec;
    int auto_active_pump;
    int auto_cycle_count;
    char auto_state_str[16];
    char auto_err_msg[32];
} net_state_t;

/* Lenh dac biet (id >= 100) gui qua cung hang doi: val = gia tri */
#define NET_CMD_SETPOINT    100 /* val = set point x100 (700..800) */
#define NET_CMD_MEASURE     101 /* bat dau do pH */
#define NET_CMD_AUTO_ENABLE 102 /* bat/tat Auto pH: val = 0 (OFF), 1 (ON) */
#define NET_CMD_SETUP_READY 103 /* da bam READY qua Sensor Setup */
#define NET_CMD_ALERT_SNOOZE 104 /* tat/snooze canh bao 5 phut: val = k (0..5) */

/* Khoi tao Wi-Fi AP+STA, DNS captive portal va web server (goi 1 lan) */
void net_start(void);

/* Forward declaration struct auto_ph_info de tranh include vong */
struct auto_ph_info_s;

/* Task chinh cap nhat trang thai de web hien thi (an toan da luong) */
void net_publish(const bool tog[NET_DEV_COUNT], float ph, float temp, float flow,
                 bool ph_inc_empty, bool ph_dec_empty, bool balance_empty, bool no_flow, int setpoint,
                 int alert, int measure, bool setup_done, const void *auto_info);

/* Lay lenh tu web (khong block). Tra ve true neu co lenh. */
bool net_poll_cmd(int *id, int *val);

/* ---- Phia web/API ---- */
void net_get_state(net_state_t *out);
bool net_post_cmd(int id, bool on); /* false neu id sai hoac hang doi day */
bool net_post_cmd_val(int id, int val); /* lenh dac biet NET_CMD_* */
const char *net_dev_name(int id);
