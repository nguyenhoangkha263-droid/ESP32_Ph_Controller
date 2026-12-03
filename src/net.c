#include "net.h"
#include "Auto_PH_Controller.h"
#include "dns_server.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "web_api.h"
#include "wifi_mgr.h"
#include <string.h>

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static net_state_t s_state;
static QueueHandle_t s_q = NULL;

typedef struct {
    int id;
    int val;
} net_cmd_t;

static const char *const s_names[NET_DEV_COUNT] = {
    "pump_circ", "pump_ph_up", "pump_ph_down", "buzzer", "light_red", "light_green", "light_yellow",
};

void net_start(void)
{
    s_q = xQueueCreate(16, sizeof(net_cmd_t));
    wifi_mgr_start();
    dns_server_start();
    web_api_start();
}

void net_publish(const bool tog[NET_DEV_COUNT], float ph, float temp, float flow,
                 bool ph_inc_empty, bool ph_dec_empty, bool balance_empty, bool no_flow, int setpoint,
                 int alert, int measure, bool setup_done, const void *auto_info)
{
    portENTER_CRITICAL(&s_mux);
    for (int i = 0; i < NET_DEV_COUNT; i++) {
        s_state.tog[i] = tog[i];
    }
    s_state.ph = ph;
    s_state.temp = temp;
    s_state.flow = flow;
    s_state.ph_inc_empty = ph_inc_empty;
    s_state.ph_dec_empty = ph_dec_empty;
    s_state.balance_empty = balance_empty;
    s_state.no_flow = no_flow;
    s_state.setpoint = setpoint;
    s_state.alert = alert;
    s_state.measure = measure;
    s_state.setup_done = setup_done;

    if (auto_info) {
        const auto_ph_info_t *ai = (const auto_ph_info_t *)auto_info;
        s_state.auto_enabled = ai->enabled;
        s_state.auto_state = (int)ai->state;
        s_state.auto_timer_sec = ai->timer_sec;
        s_state.auto_active_pump = ai->active_dose_pump;
        s_state.auto_cycle_count = ai->cycle_count;
        strncpy(s_state.auto_state_str, ai->state_str ? ai->state_str : "IDLE", sizeof(s_state.auto_state_str) - 1);
        s_state.auto_state_str[sizeof(s_state.auto_state_str) - 1] = '\0';
        strncpy(s_state.auto_err_msg, ai->err_msg ? ai->err_msg : "", sizeof(s_state.auto_err_msg) - 1);
        s_state.auto_err_msg[sizeof(s_state.auto_err_msg) - 1] = '\0';
    }

    portEXIT_CRITICAL(&s_mux);
}

void net_get_state(net_state_t *out)
{
    portENTER_CRITICAL(&s_mux);
    *out = s_state;
    portEXIT_CRITICAL(&s_mux);
}

bool net_poll_cmd(int *id, int *val)
{
    net_cmd_t c;
    if (!s_q || xQueueReceive(s_q, &c, 0) != pdTRUE) {
        return false;
    }
    *id = c.id;
    *val = c.val;
    return true;
}

bool net_post_cmd(int id, bool on)
{
    if (!s_q || id < 0 || id >= NET_DEV_COUNT) {
        return false;
    }
    net_cmd_t c = {.id = id, .val = on ? 1 : 0};
    return xQueueSend(s_q, &c, 0) == pdTRUE;
}

bool net_post_cmd_val(int id, int val)
{
    if (!s_q || (id != NET_CMD_SETPOINT && id != NET_CMD_MEASURE && id != NET_CMD_AUTO_ENABLE && id != NET_CMD_SETUP_READY && id != NET_CMD_ALERT_SNOOZE)) {
        return false;
    }
    net_cmd_t c = {.id = id, .val = val};
    return xQueueSend(s_q, &c, 0) == pdTRUE;
}
const char *net_dev_name(int id)
{
    return (id >= 0 && id < NET_DEV_COUNT) ? s_names[id] : "";
}
