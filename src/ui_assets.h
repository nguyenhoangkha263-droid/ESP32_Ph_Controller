/* Tu dong sinh boi tools/make_assets.py - khong sua tay */
#pragma once
#include <stdint.h>

#define UI_SCREEN_W 320
#define UI_SCREEN_H 240
#define UI_FRAME_BYTES (UI_SCREEN_W * UI_SCREEN_H * 2)

enum {
    UI_PAGE_P0,
    UI_PAGE_P1,
    UI_PAGE_AUTO1,
    UI_PAGE_AUTO2,
    UI_PAGE_AUTO3,
    UI_PAGE_MAN1,
    UI_PAGE_MAN2,
    UI_PAGE_MAN3,
    UI_PAGE_SETUP,
    UI_PAGE_TIMER,
    UI_PAGE_ALERT0,
    UI_PAGE_ALERT1,
    UI_PAGE_ALERT2,
    UI_PAGE_ALERT3,
    UI_PAGE_ALERT4,
    UI_PAGE_ALERT5,
    UI_PAGE_COUNT
};
extern const uint8_t img_p0[], img_p1[], img_auto1[], img_auto2[], img_auto3[], img_man1[], img_man2[], img_man3[], img_setup[], img_timer[], img_alert0[], img_alert1[], img_alert2[], img_alert3[], img_alert4[], img_alert5[];

typedef struct { int16_t x, y, w, h; } ui_rect_t;

/* Truong so: pat 'd' = chu so, '.' / ':' = dau. glyph[o][0..9] = chu so, glyph[o][10] = dau cham / hai cham */
enum { UI_KIND_PH, UI_KIND_TEMP, UI_KIND_FLOW, UI_KIND_TIMER, UI_KIND_SETPOINT };
#define UI_FIELD_CH 5
#define UI_FIELD_COUNT 20
typedef struct {
    uint8_t page, kind;
    char pat[UI_FIELD_CH + 1];
    char def[UI_FIELD_CH + 1];
    ui_rect_t slot[UI_FIELD_CH];
    const uint8_t *glyph[UI_FIELD_CH][11];
} ui_field_t;
extern const ui_field_t ui_fields[UI_FIELD_COUNT];

/* Toggle. img[0] = OFF, img[1] = ON */
#define UI_TOG_PUMP_CIRC 0
#define UI_TOG_PUMP_INC 1
#define UI_TOG_PUMP_DEC 2
#define UI_TOG_BUZZER 3
#define UI_TOG_LIGHT_RED 4
#define UI_TOG_LIGHT_GREEN 5
#define UI_TOG_LIGHT_YELLOW 6
#define UI_TOG_COUNT 7
typedef struct {
    uint8_t page, def_on;
    ui_rect_t r, hit;
    const uint8_t *img[2];
} ui_toggle_t;
extern const ui_toggle_t ui_toggles[UI_TOG_COUNT];

/* Vung 2 trang thai. Pump: img[0] = STOPPED, img[1] = RUNNING. Tank: img[0] = SUFFICIENT, img[1] = LOW LEVEL */
#define UI_SW_APUMP_CIRC 0
#define UI_SW_APUMP_INC 1
#define UI_SW_APUMP_DEC 2
#define UI_SW_ATANK_INC 3
#define UI_SW_ATANK_DEC 4
#define UI_SW_ATANK_BAL 5
#define UI_SW_MTANK_INC 6
#define UI_SW_MTANK_DEC 7
#define UI_SW_MTANK_BAL 8
#define UI_SW_COUNT 9
typedef struct {
    uint8_t page, def;
    ui_rect_t r;
    const uint8_t *img[2];
} ui_swap_t;
extern const ui_swap_t ui_swaps[UI_SW_COUNT];

/* Thanh pH Set Point (Auto 1): dai r = [x, y, w, h] gom track + nui; x nui (anh goc 1536) = x0 + (v - 7.00) * w */
#define UI_SLIDER_MIN_X100 700
#define UI_SLIDER_MAX_X100 800
typedef struct {
    uint8_t page;
    ui_rect_t r, hit;
    const uint8_t *empty, *full, *knob, *alpha;
    int16_t kw, kh, kdx, ky;
    float x0, w;
} ui_slider_t;
extern const ui_slider_t ui_slider;

enum { UI_BTN_AUTO, UI_BTN_MANUAL, UI_BTN_MEASURE, UI_BTN_HOME, UI_BTN_ABOUT, UI_BTN_BACK, UI_BTN_NEXT, UI_BTN_READY };
#define UI_BTN_COUNT 18
typedef struct {
    uint8_t page, id;
    ui_rect_t r, hit;
} ui_button_t;
extern const ui_button_t ui_buttons[UI_BTN_COUNT];
