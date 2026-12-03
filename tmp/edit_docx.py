# -*- coding: utf-8 -*-
import sys, os, copy
sys.path.insert(0, 'tmp')
from dx import *
import docx
from docx.oxml.ns import qn

SRC_DOC = 'BaoCao_DATN_112.docx'
OUT_DOC = 'BaoCao_DATN_112_ChinhSua.docx'
F = 'tmp/flow/'
d = docx.Document(SRC_DOC)
P = list(d.paragraphs)
T = list(d.tables)
T37P = copy.deepcopy(T[37]._tbl)
errs = []


def safe(fn, *a, **k):
    try:
        return fn(*a, **k)
    except Exception as e:
        errs.append((fn.__name__, str(a[1:3])[:140], str(e)[:160]))


def R(i, old, new):
    return safe(repl, P[i], old, new)


# ---- templates ----
TP_BODY, TP_H2, TP_H3 = P[490], P[474], P[508]
TP_CAPFIG, TP_CAPTBL, TP_SRC = P[487], P[481], P[482]
TP_CODE, TP_FIG, TP_EQ = P[498], P[486], P[510]


def S(t):
    return new_p(TP_BODY, t)


def H2(t):
    return new_p(TP_H2, runs=[make_run(t)])


def H3(t):
    return new_p(TP_H3, runs=[make_run(t)])


def CAPF(num, title):
    return new_p(TP_CAPFIG, runs=[make_run('Hình %s. ' % num, bold=True), make_run(title)])


def CAPT(num, title):
    return new_p(TP_CAPTBL, runs=[make_run('Bảng %s. ' % num, bold=True), make_run(title)])


def SRC(t='Nguồn: nhóm thực hiện'):
    return new_p(TP_SRC, t, kind='src')


def CODE(lines):
    out = []
    for l in lines:
        p = new_p(TP_CODE, l, kind='code')
        ppr = p.find(qn('w:pPr'))
        for x in ppr.findall(qn('w:keepNext')):
            ppr.remove(x)
        out.append(p)
    return out


def seq(ref, els):
    ref = getattr(ref, '_p', ref)
    ref = getattr(ref, '_tbl', ref)
    for e in els:
        ref.addnext(e)
        ref = e
    return ref


def FIG(ref, img, num, title, wcm=15.5):
    return seq(ref, [picture_par(d, TP_FIG, F + img, wcm), CAPF(num, title), SRC()])


def OLD_FIG(*idx):
    for i in idx:
        mark_del_el(P[i]._p)


def REPLP(i, texts, tpl=None):
    """mark paragraph i deleted, add green paragraph(s) after it; return last element"""
    del_par(P[i])
    return seq(P[i], [new_p(tpl if tpl is not None else P[i], t) for t in texts])


def TABLE(ref, num, title, header, rows, widths, srctext='Nguồn: nhóm thực hiện, theo mã nguồn'):
    cap = CAPT(num, title)
    ref = getattr(ref, '_p', ref)
    ref = getattr(ref, '_tbl', ref)
    ref.addnext(cap)
    t = new_table_after(cap, T37P, header, rows, widths)
    s = SRC(srctext)
    t.addnext(s)
    return s


def tc(tbl, r, c):
    return tbl.rows[r].cells[c]


def CS(tbl, r, c, text, code=False):
    return safe(cell_set, tc(tbl, r, c)._tc, text, code)


# =============== code excerpts ===============
PH_CODE = [
    'static float ph_sensor_read_full(int *out_adc_mv, float *out_sensor_mv)',
    '{',
    '    if (sensors_pumps_busy())            /* bơm đang chạy hoặc vừa dừng < 1 s */',
    '        return s_last_stable_ph;         /* bỏ qua ADC, giữ giá trị cũ */',
    '',
    '    int samples[64];',
    '    for (int i = 0; i < 64; i++) {       /* 64 mẫu x 400 us = 25,6 ms */',
    '        adc_oneshot_read(s_adc1_handle, ADC_CHANNEL_3, &samples[i]);',
    '        esp_rom_delay_us(400);',
    '    }',
    '    /* sắp xếp chèn: samples[] tăng dần */',
    '    for (int i = 1; i < 64; i++) {',
    '        int key = samples[i], j = i - 1;',
    '        while (j >= 0 && samples[j] > key) { samples[j + 1] = samples[j]; j--; }',
    '        samples[j + 1] = key;',
    '    }',
    '    int sum = 0;',
    '    for (int i = 14; i < 50; i++) sum += samples[i];   /* bỏ 14 thấp, 14 cao */',
    '    int raw_val = sum / 36;',
    '',
    '    adc_cali_raw_to_voltage(s_adc1_cali_handle, raw_val, &voltage_mv);',
    '    float v = (float)voltage_mv * PH_DIVIDER_RATIO;    /* x 1,5 */',
    '',
    '    float diff = fabsf(v - s_ema_sensor_mv), alpha;',
    '    if      (diff > 120.0f) alpha = 0.80f;',
    '    else if (diff >  50.0f) alpha = 0.50f;',
    '    else if (diff >  20.0f) alpha = 0.20f;',
    '    else if (diff >   8.0f) alpha = 0.08f;',
    '    else                    alpha = 0.035f;',
    '    s_ema_sensor_mv += alpha * (v - s_ema_sensor_mv);',
    '',
    '    float ph = PH_CALI_POINT1_PH +',
    '               PH_CALI_SLOPE * (s_ema_sensor_mv - PH_CALI_POINT1_MV) + PH_CALI_OFFSET;',
    '    if (ph < 0.0f)  ph = 0.0f;',
    '    if (ph > 14.0f) ph = 14.0f;',
    '    if (fabsf(ph - s_last_stable_ph) < 0.02f) ph = s_last_stable_ph;',
    '    else                                      s_last_stable_ph = ph;',
    '    return ph;',
    '}',
]

AUTO_CODE = [
    'void auto_ph_loop(void)',
    '{',
    '    if (!s_enabled) return;',
    '    sensors_get_cached(&s);',
    '    if (s.ph < 0.0f || s.ph > 14.0f) {            /* cảm biến lỗi */',
    '        stop_all_pumps();',
    '        app_toggle_set(UI_TOG_LIGHT_RED, true);',
    '        s_err_msg = "pH Sensor Error";',
    '        s_state = AUTO_PH_STATE_ERROR;  return;',
    '    }',
    '    float sp = (float)app_get_setpoint() / 100.0f;',
    '    float stop_upper = sp + AUTO_PH_STOP_DEADBAND;   /* 0,20 */',
    '    float stop_lower = sp - AUTO_PH_STOP_DEADBAND;',
    '',
    '    switch (s_state) {',
    '    case AUTO_PH_STATE_COUNTDOWN:                 /* và SETTLING (gộp để rút gọn) */',
    '        if (elapsed_sec >= s_state_duration_sec) {',
    '            /* SETTLING: trước đó kiểm tra s_cycle_count >= AUTO_PH_MAX_CYCLES',
    '               hoặc s_total_dose_sec >= AUTO_PH_MAX_TOTAL_DOSE_SEC -> COMPLETED */',
    '            if (s.ph > stop_upper) {              /* pH cao: châm -pH */',
    '                if (s.ph_dec_empty) { /* ERROR "Can -pH Rong!" */ return; }',
    '                app_toggle_set(UI_TOG_PUMP_CIRC, true);',
    '                app_toggle_set(UI_TOG_PUMP_DEC,  true);',
    '                app_toggle_set(UI_TOG_PUMP_INC,  false);',
    '                switch_state(AUTO_PH_STATE_DOSING, AUTO_PH_MIN_DOSE_SEC);',
    '            } else if (s.ph < stop_lower) {       /* pH thấp: châm +pH */',
    '                /* đối xứng: ph_inc_empty, UI_TOG_PUMP_INC */',
    '            } else {                              /* trong vùng dừng: đạt */',
    '                stop_all_pumps();',
    '                app_toggle_set(UI_TOG_LIGHT_GREEN, true);',
    '                switch_state(AUTO_PH_STATE_COMPLETED, 0);',
    '                app_go_home();',
    '            }',
    '        }',
    '        break;',
    '    case AUTO_PH_STATE_DOSING:',
    '        if (elapsed_sec >= s_state_duration_sec) {',
    '            stop_chemical_pumps();                /* bơm tuần hoàn vẫn chạy */',
    '            s_total_dose_sec += AUTO_PH_MIN_DOSE_SEC;',
    '            s_cycle_count++;',
    '            switch_state(AUTO_PH_STATE_MIXING, AUTO_PH_MIX_SEC);',
    '        }',
    '        break;',
    '    case AUTO_PH_STATE_MIXING:',
    '        if (elapsed_sec >= s_state_duration_sec) {',
    '            stop_all_pumps();',
    '            switch_state(AUTO_PH_STATE_SETTLING, AUTO_PH_SETTLE_SEC);',
    '        }',
    '        break;',
    '    case AUTO_PH_STATE_COMPLETED:                 /* lệch quá ±0,30 -> chạy lại */',
    '        if (s.ph > sp + AUTO_PH_RESTART_DEADBAND ||',
    '            s.ph < sp - AUTO_PH_RESTART_DEADBAND) {',
    '            s_cycle_count = 0;',
    '            switch_state(AUTO_PH_STATE_COUNTDOWN, AUTO_PH_COUNTDOWN_SEC);',
    '        }',
    '        break;',
    '    }',
    '}',
]

SET_CODE = [
    '/* POST /api/set  body {"id":0,"on":true}  (hoặc ?id=0&on=1) */',
    'static esp_err_t h_set(httpd_req_t *req)',
    '{',
    '    if (!check_auth(req)) return ESP_OK;',
    '    long id = -1, on = -1;',
    '    /* ... đọc id, on từ query hoặc từ thân JSON (json_get_int) ... */',
    '    if (id < 0 || id >= NET_DEV_COUNT || (on != 0 && on != 1))',
    '        return send_err(req, "400 Bad Request", "invalid id/on");',
    '    if (!net_post_cmd((int)id, on == 1))       /* đưa lệnh vào hàng đợi */',
    '        return send_err(req, "503 Service Unavailable", "busy");',
    '    return send_json(req, "{\\"ok\\":true}");',
    '}',
]

BUSY_CODE = [
    'bool sensors_pumps_busy(void)',
    '{',
    '    if (s_pumps_running) return true;',
    '    if (s_pumps_stopped_time_us > 0) {',
    '        int64_t elapsed_us = esp_timer_get_time() - s_pumps_stopped_time_us;',
    '        if (elapsed_us < 1000000ULL) return true;   /* chưa đủ 1 s sau khi dừng bơm */',
    '    }',
    '    return false;',
    '}',
]

INI_CODE = [
    '[env:esp32s3]',
    'platform = espressif32',
    'board = esp32-s3-devkitc-1',
    'framework = espidf',
    'monitor_speed = 115200',
    'board_upload.flash_size = 8MB',
    'board_build.flash_size = 8MB',
    'board_build.partitions = partitions.csv',
]

# =============== abstract, overview, chapter 2/3 text ===============
R(68, 'đọc trong cửa sổ 60 giây có lấy trung bình', 'lấy 64 mẫu liên tiếp, lọc trung bình cắt tỉa, lọc EMA thích nghi')
R(68, 'theo xung thời gian', 'với thời gian bơm cố định 4 giây mỗi liều')
R(68, 'ESP32-S3 tự phát mạng Wi-Fi riêng; người dùng kết nối điện thoại vào mạng này để giám sát và điều khiển hệ thống qua giao diện web, không cần router hay Internet.',
  'ESP32-S3 chạy Wi-Fi ở chế độ AP+STA: tự phát mạng riêng để điện thoại kết nối trực tiếp (không cần router) và có thể kết nối vào router; người dùng giám sát, điều khiển qua giao diện web hoặc màn hình cảm ứng TFT tại chỗ.')
R(74, 'is averaged over a 60-second window', 'is sampled 64 times, filtered with a trimmed mean and an adaptive exponential moving average')
R(74, 'adds small timed doses', 'adds small fixed 4-second doses')
R(74, 'The ESP32-S3 runs as a Wi-Fi access point, and the user connects a phone directly to it to monitor and control the system through a web page, without a router or Internet access.',
  'The ESP32-S3 runs Wi-Fi in AP+STA mode: it broadcasts its own network that a phone can join directly (no router needed) and can also join a router; the user monitors and controls the system through a web page or the local TFT touch screen.')
safe(ins_after, P[101], 'quản lý Wi-Fi', ', giao diện cảm ứng TFT, lưu trữ cấu hình NVS')
R(256, 'khi pH đã gần giá trị đặt thì giảm liều để tránh vượt quá', 'khi pH đã vào vùng ±0,20 quanh giá trị đặt thì dừng, không châm thêm')
R(268, 'theo một xung ngắn rồi tắt và chờ', 'theo một xung cố định 4 giây rồi tắt và chờ trộn')
R(275, 'và giảm liều khi gần giá trị đặt thay vì bơm liên tục', 'cố định 4 giây thay vì bơm liên tục')
R(275, 'sau mỗi lần bơm có thời gian chờ hòa trộn; đọc pH trong một khoảng thời gian đủ dài và lấy trung bình',
  'sau mỗi lần bơm có thời gian trộn và lắng; chỉ đo pH khi các bơm đã dừng và lọc số đo nhiều tầng (lấy mẫu nhiều lần, trung bình cắt tỉa, EMA)')
R(299, 'Đề tài dùng chế độ AP.', 'Đề tài dùng chế độ AP kết hợp station (AP+STA), trong đó phần AP là chính.')
R(299, 'không cần router hay mạng Internet (Hình 2.9)', 'không cần router (Hình 2.9); đồng thời ESP32-S3 có thể kết nối vào router của gia đình ở chế độ station')
R(305, 'trên mạng Wi-Fi do chính ESP32-S3 phát', 'trên mạng Wi-Fi do ESP32-S3 phát hoặc mạng router mà nó kết nối vào')
R(402, 'Do chương trình không cho hai bơm hóa chất chạy cùng lúc', 'Do ở chế độ tự động mỗi liều chỉ bật một bơm hóa chất cùng bơm tuần hoàn')
R(420, 'Các giới hạn an toàn như thời gian tối đa mỗi lần bơm và không cho hai bơm hóa chất chạy đồng thời được thực hiện trong phần mềm',
  'Các giới hạn an toàn trong phần mềm gồm thời gian cố định mỗi liều, mỗi liều chỉ dùng một bơm hóa chất, giới hạn số chu kỳ và tổng thời gian châm')
R(422, 'Nhóm chọn chế độ điểm truy cập của ESP32-S3 [31]', 'Nhóm chọn chế độ AP+STA của ESP32-S3 [31], trong đó phần AP là chính')
R(422, 'Cách này không cần router hay mạng Internet', 'Chế độ AP không cần router hay mạng Internet')
safe(append_text, P[422], ' Song song đó, ESP32-S3 có thể kết nối vào router qua chế độ station (thông tin lưu trong NVS, đổi được từ trang /wifi).')
R(440, 'Các màn hình chức năng chính', 'Các màn hình chức năng chính (16 trang ảnh dựng sẵn lưu trong flash)')
R(446, '[T3.20: ý nghĩa ba đèn: báo mức nước ba ngăn hay báo trạng thái pH]',
  '(đèn vàng báo chế độ tự động đang chạy, đèn xanh báo đã đạt giá trị pH đặt, đèn đỏ báo lỗi, mục 4.6)')
R(446, 'Còi được dùng để báo các sự kiện cần người vận hành chú ý.',
  'Còi do người vận hành bật hoặc tắt thủ công trên màn hình hoặc trên web; phần mềm hiện không tự bật còi khi có cảnh báo.')

# ---- chapter 3 tables ----
edit_table(T[14], {
    4: [None, 'Chế độ thủ công: bật, tắt từng bơm, còi và đèn để kiểm tra và gỡ lỗi', None],
    9: [None, 'ESP32-S3 phát mạng Wi-Fi riêng (AP) để điện thoại kết nối trực tiếp, không cần router; đồng thời có thể kết nối vào router (STA)', None],
})
edit_table(T[15], {3: [None, 'Mỗi liều ở chế độ tự động chỉ dùng một bơm hóa chất; thời gian mỗi liều cố định 4 s; có giới hạn tổng thời gian châm', ]})
edit_table(T[17], {
    2: ['Đèn báo 1 / 2 / 3 (xanh / vàng / đỏ)', None],
    5: ['Cảm biến mức ngăn hóa chất 1 / 2 (ADC1_CH4 / CH5, tương tự)', None],
    6: ['Cảm biến mức ngăn trộn (ADC1_CH7, tương tự)', '8'],
    11: ['Chân số dự phòng cho cảm biến ngăn trộn (PIN_SENSOR_BALANCE_ALT)', '36'],
})
edit_table(T[22], {
    1: [None, 'AP + STA (APSTA)'],
    2: [None, 'PoolCtrl-XXXX (XXXX là hai byte cuối của địa chỉ MAC), WPA2'],
    3: [None, 'Khai báo trong tệp net_config.h'],
    4: [None, '192.168.4.1 (mạng 192.168.4.0/24, ESP32-S3 cấp địa chỉ bằng DHCP)'],
    5: [None, 'Điện thoại kết nối vào mạng trên, mở trình duyệt (trang cấu hình tự mở nhờ captive portal)'],
})
edit_table(T[25], {
    1: [None, None, 'Chạm màn hình để vào trang chọn chế độ; tự quay về sau 60 s không thao tác'],
    2: ['Chế độ tự động (AUTO1 – AUTO3)', 'Thanh trượt pH đặt 7,00 – 8,00, trạng thái, đếm ngược, số chu kỳ', 'Kéo thanh trượt, chạm OK ở hộp thoại xác nhận để bật'],
    3: ['Chế độ thủ công (MAN1 – MAN3)', 'Trạng thái từng bơm, còi, đèn', 'Chạm công tắc để bật hoặc tắt'],
    4: ['Hiệu chuẩn cảm ứng', 'Các điểm chuẩn trên màn hình', 'Chạm theo hướng dẫn khi khởi động nếu chưa có dữ liệu lưu trong NVS'],
    5: ['Cảnh báo (ALERT0 – ALERT5)', 'pH cao/thấp, không có lưu lượng, ngăn trộn tràn, hết +pH, hết −pH', 'Nút X để tạm tắt 5 phút'],
}, extra=[['SETUP, TIMER', 'Trang khởi động; trang đếm 30 s khi đo pH', 'Tự chuyển trang']])
edit_table(T[66], {5: [None, None, 'Đầu ra tương tự (đọc bằng ADC1)', None]})
safe(repl, T[45].rows[4].cells[0].paragraphs[0], '(4.2)', '(4.3)')
safe(repl, T[45].rows[4].cells[1].paragraphs[0], '\u221280,66', '+80,66')

# =============== CHAPTER 4 ===============
R(473, 'quản lý Wi-Fi và các cơ chế bảo vệ.', 'quản lý Wi-Fi, giao diện cảm ứng TFT, lưu trữ cấu hình NVS và các cơ chế bảo vệ.')
R(473, 'lưu đồ và mã giả; mã nguồn đầy đủ', 'lưu đồ và các đoạn mã trích từ mã nguồn; mã nguồn đầy đủ')
R(473, 'Các giá trị tham số trong chương lấy từ chương trình thực tế; chỗ nào cần đối chiếu với mã nguồn được đánh dấu.',
  'Các giá trị tham số trong chương lấy trực tiếp từ mã nguồn của dự án.')

# ---- 4.1 ----
R(480, 'và các thư viện sử dụng', 'và phân vùng bộ nhớ; dự án không dùng thư viện ngoài, mọi trình điều khiển ngoại vi do nhóm tự viết trên ESP-IDF')
edit_table(T[32], {
    3: [None, 'ESP-IDF (framework = espidf, nền tảng espressif32, bo mạch esp32-s3-devkitc-1)', None],
    4: ['Điều khiển màn hình TFT và cảm ứng', 'Trình điều khiển ILI9341 và XPT2046 tự viết trên driver SPI của ESP-IDF (esp_driver_spi, esp_driver_gpio)', None],
    5: ['Web server', 'esp_http_server (ESP-IDF)', None],
    6: ['Wi-Fi và mạng', 'esp_wifi, esp_netif, esp_event, lwip (ESP-IDF); máy chủ DNS captive portal tự viết (dns_server.c)', 'Phát mạng AP và kết nối STA (AP+STA)'],
    7: ['Cảm biến DS18B20', 'Tự viết, giao tiếp 1-Wire bằng bit-banging trên GPIO47; không dùng thư viện ngoài', None],
}, extra=[
    ['Đọc ADC', 'esp_adc (adc_oneshot, hiệu chuẩn curve fitting), esp_timer, esp_rom', 'Đọc pH, mức; đo thời gian'],
    ['Lưu cấu hình', 'nvs_flash (ESP-IDF)', 'Giá trị pH đặt, hiệu chuẩn cảm ứng, thông tin Wi-Fi'],
])
CS(T[33], 0, 0, INI_CODE, code=True)
last = seq(T[33]._tbl, [S('Tệp partitions.csv chia bộ nhớ flash 8 MB thành ba phân vùng: nvs (địa chỉ 0x9000, 24 KB) để lưu cấu hình, phy_init (0xF000, 4 KB) và factory (0x10000, khoảng 7,9 MB) chứa chương trình. Tệp src/CMakeLists.txt khai báo các thành phần ESP-IDF được sử dụng: esp_driver_spi, esp_driver_gpio, esp_adc, esp_timer, esp_rom, esp_wifi, esp_netif, esp_event, esp_http_server, nvs_flash và lwip.')])

# ---- 4.2 ----
R(484, 'Tiếp theo, chương trình đọc các cấu hình đã lưu trong bộ nhớ không mất khi tắt nguồn, gồm giá trị pH đặt và các tham số của chế độ tự động. Sau đó chương trình khởi tạo màn hình, phát mạng Wi-Fi ở chế độ điểm truy cập (mục 4.9) và khởi động web server.',
  'Tiếp theo, chương trình đọc cảm biến lần đầu, khởi tạo bộ điều khiển tự động (auto_ph_init), công bố trạng thái cho tầng mạng và khởi động mạng (net_start: Wi-Fi AP+STA, máy chủ DNS và web server, mục 4.8 và 4.9). Cuối cùng chương trình khởi tạo màn hình TFT và cảm ứng (nạp hiệu chuẩn cảm ứng từ NVS), nạp giá trị pH đặt đã lưu rồi hiển thị trang SETUP.')
txt485 = [
    'Sau khi khởi tạo, chương trình chạy vòng lặp chính trong tác vụ app_main với chu kỳ 20 ms. Mỗi vòng lặp lần lượt: (1) đọc cảm ứng và xử lý thao tác chạm; (2) cập nhật bộ đếm của hộp thoại xác nhận; (3) lấy các lệnh do web gửi tới qua hàng đợi (net_poll_cmd); (4) cứ mỗi 1 giây thì đọc cảm biến (sensors_update), làm mới các trường hiển thị và công bố trạng thái cho web (publish_state); (5) chạy bộ đếm thời gian của lệnh đo pH (measure_tick); (6) luân phiên trang chủ và trang cảnh báo (home_cycle); (7) tự quay về màn hình chính sau 60 s không thao tác; (8) gọi auto_ph_loop() để chạy máy trạng thái của chế độ tự động. Mọi khoảng chờ dài (đếm ngược, trộn, lắng) được quản lý bằng mốc thời gian esp_timer_get_time() thay vì lệnh chờ chặn, nên vòng lặp luôn phản hồi được màn hình và web.',
    'Chương trình gồm một tác vụ chính và ba thành phần chạy nền: tác vụ máy chủ HTTP của esp_http_server, tác vụ DNS (UDP cổng 53, mức ưu tiên 2, ngăn xếp 4096 byte) và bộ hẹn giờ FreeRTOS thử kết nối lại Wi-Fi. Để tránh tranh chấp, web không bao giờ điều khiển GPIO hay màn hình trực tiếp: các lệnh được đưa vào hàng đợi 16 phần tử (net_post_cmd) và chỉ tác vụ chính lấy ra thực hiện; trạng thái dùng chung được sao chép trong vùng khóa mutex (net_publish, net_get_state), còn số liệu cảm biến được lưu đệm trong vùng khóa portMUX (sensors_get_cached). Hàm app_toggle_set() là đường duy nhất làm thay đổi một thiết bị (cập nhật màn hình, GPIO, thông báo cho khối cảm biến và công bố trạng thái) và chỉ được gọi từ tác vụ chính. Các mô-đun của mã nguồn được liệt kê ở Bảng 4.8 (mục 4.11).',
]
last = REPLP(485, txt485)
OLD_FIG(486, 487, 488)
FIG(P[488], 'f42.png', '4.2', 'Lưu đồ chương trình tổng thể: khởi tạo và vòng lặp chính', 15.5)

# ---- 4.3 ----
REPLP(490, [
    'Trong mã nguồn, giá trị pH được tính trong hàm ph_sensor_read_full() (tệp sensors.c) và được gọi mỗi 1 giây từ sensors_update(); kết quả được lưu đệm để màn hình, web và bộ điều khiển tự động cùng sử dụng. Điểm quan trọng của thiết kế là pH chỉ được đo khi tất cả các bơm đã dừng: khi một bơm đang chạy, hoặc vừa dừng chưa đủ 1 giây, hàm bỏ qua việc đọc ADC và trả về giá trị pH ổn định của lần trước (sensors_pumps_busy). Lý do là động cơ bơm và dây dẫn công suất gây nhiễu điện từ lên tín hiệu ADC của điện cực pH. Ở chế độ tự động, thời gian trộn 120 s và thời gian lắng 5 s sau mỗi liều (mục 4.6) bảo đảm giá trị pH dùng để ra quyết định là giá trị đã ổn định.'])
R(491, 'Trong cửa sổ đọc, chương trình lấy mẫu ADC theo chu kỳ Δt.',
  'Mỗi lần đọc, chương trình lấy 64 mẫu ADC liên tiếp cách nhau 400 µs (tổng 25,6 ms, dài hơn một chu kỳ 20 ms của lưới điện 50 Hz nên triệt được nhiễu 50 Hz), sắp xếp các mẫu bằng sắp xếp chèn, bỏ 14 mẫu thấp nhất và 14 mẫu cao nhất rồi lấy trung bình 36 mẫu ở giữa.')
R(491, 'Mỗi mẫu thô được chuyển', 'Giá trị trung bình thô được chuyển')
safe(append_text, P[491], ' Nếu cơ chế hiệu chuẩn ADC không khởi tạo được, chương trình quy đổi dự phòng theo mV = raw × 3100 / 4095. Điện áp thu được được nhân với hệ số 1,5 (PH_DIVIDER_RATIO) để khôi phục điện áp ngõ ra của bo chuyển đổi trước cầu phân áp 10 kΩ/20 kΩ, rồi qua bộ lọc EMA thích nghi (mục 4.4.1), đổi sang pH bằng đường hiệu chuẩn hai điểm (mục 4.4.2) và chốt hiển thị bằng vùng chết 0,02 pH.')
edit_table(T[34], {
    4: ['Số mẫu mỗi lần đọc', '64', 'PH_SAMPLES'],
    5: ['Khoảng cách giữa hai mẫu', '400 µs (tổng 25,6 ms)', 'esp_rom_delay_us(400)'],
    6: ['Số mẫu giữ lại sau cắt tỉa', '36 (bỏ 14 thấp nhất, 14 cao nhất)', 'Trung bình mẫu thứ 15 đến 50'],
}, extra=[
    ['Hệ số cầu phân áp', '1,5 (10 kΩ / 20 kΩ)', 'PH_DIVIDER_RATIO'],
    ['Chu kỳ cập nhật pH', '1 s', 'SENSOR_PERIOD_MS'],
    ['Hệ số EMA α', '0,80 / 0,50 / 0,20 / 0,08 / 0,035 theo độ lệch', 'Mục 4.4.1'],
    ['Vùng chết hiển thị', '0,02 pH', 'Giữ số cũ nếu thay đổi nhỏ hơn'],
    ['Giữ giá trị khi bơm chạy', 'Bơm chạy hoặc vừa dừng chưa đủ 1 s', 'sensors_pumps_busy()'],
])
OLD_FIG(494, 495, 496)
last = FIG(P[496], 'f43.png', '4.3', 'Lưu đồ đọc và xử lý tín hiệu cảm biến pH (hàm ph_sensor_read_full)', 15.0)
for i in range(497, 507):
    del_par(P[i])
seq(P[506], [S('Đoạn mã chính của hàm đọc pH trong sensors.c (đã rút gọn phần chú thích và kiểm tra con trỏ):')] + CODE(PH_CODE))

# ---- 4.4 ----
R(508, 'Lọc bằng giá trị trung bình', 'Lọc trung bình cắt tỉa và lọc EMA thích nghi')
R(509, 'Kết quả của mỗi cửa sổ đọc là trung bình cộng của N mẫu điện áp:',
  'Với 64 mẫu đã sắp xếp tăng dần V_{(1)} ≤ … ≤ V_{(64)}, giá trị đại diện của một lần đọc là trung bình của 36 mẫu ở giữa (bỏ 14 mẫu mỗi đầu):')
del_par(P[510])
eq1 = eq_par(TP_EQ, mr('V\u0304') + mr('=') + mfrac(mr('1'), mr('36')) + mnary('\u2211', mr('i=15'), mr('50'), msub(mr('V'), mr('(i)'))), '4.1')
P[510]._p.addnext(eq1)
del_par(P[511])
eq2 = eq_par(TP_EQ, msub(mr('V'), mr('f')) + mr('(k)=') + msub(mr('V'), mr('f')) + mr('(k−1)+α·(V(k)−') + msub(mr('V'), mr('f')) + mr('(k−1))'), '4.2')
seq(P[511], [
    S('Cắt bỏ các mẫu ở hai đầu giúp loại các xung gai nhiễu mà trung bình thông thường không loại được; nhờ lấy mẫu trong 25,6 ms (dài hơn một chu kỳ 20 ms của lưới điện), phần gợn 50 Hz cũng bị triệt tiêu. Lấy trung bình nhiều mẫu cũng là cách giảm nhiễu được Espressif gợi ý cho ADC của ESP32-S3 [26]. Bộ lọc này kết hợp với mạch lọc RC phần cứng ở mục 3.4.4: mạch RC chặn nhiễu tần số cao trước khi lấy mẫu, còn lọc cắt tỉa loại bỏ phần nhiễu xung còn lại.'),
    S('Sau cầu phân áp, điện áp V (mV) được đưa qua bộ lọc trung bình mũ (EMA) thích nghi:'),
    eq2,
    S('trong đó V_{f}(k) là điện áp sau lọc ở lần đọc thứ k và hệ số α phụ thuộc vào độ lệch |V(k) − V_{f}(k−1)|: α = 0,80 khi độ lệch lớn hơn 120 mV (đầu đo vừa chuyển sang dung dịch khác), 0,50 khi lớn hơn 50 mV, 0,20 khi lớn hơn 20 mV, 0,08 khi lớn hơn 8 mV và 0,035 khi độ lệch không quá 8 mV. Khi số đo đã ổn định, α nhỏ cho đáp ứng rất mượt nên chữ số pH đứng yên; khi môi trường thay đổi lớn, α lớn giúp số đo bám theo trong vài giây. Cuối cùng, nếu pH mới tính lệch pH đang hiển thị dưới 0,02 thì giữ nguyên giá trị cũ.'),
])
R(513, 'Điện áp trung bình', 'Điện áp sau lọc EMA')
del_par(P[514])
eq3 = eq_par(TP_EQ, mr('S=') + mfrac(msub(mr('V'), mr('2')) + mr('−') + msub(mr('V'), mr('1')), msub(mr('pH'), mr('2')) + mr('−') + msub(mr('pH'), mr('1'))), '4.3')
eq4 = eq_par(TP_EQ, mr('pH=') + msub(mr('pH'), mr('1')) + mr('+') + mfrac(mr('V−') + msub(mr('V'), mr('1')), mr('S')), '4.4')
seq(P[514], [eq3, eq4])
R(515, 'trong đó V1, V2', 'trong đó V là điện áp sau lọc EMA, V1, V2')
R(518, '(4.2)', '(4.3)')
R(519, ' [T4.14: xác nhận cách cập nhật giá trị hiệu chuẩn khi hiệu chuẩn lại]',
  ' (sửa các hằng số PH_CALI_POINT1_PH, PH_CALI_POINT1_MV, PH_CALI_POINT2_PH, PH_CALI_POINT2_MV trong sensors.c; độ dốc PH_CALI_SLOPE được tính tự động từ hai điểm này)')
R(520, 'Thay vào (4.2), nhóm tính được S = (1570,5 − 1987,5)/(9,18 − 4,01) ≈ −80,66 mV/pH',
  'Thay vào (4.3), nhóm tính được S = (1987,5 − 1570,5)/(9,18 − 4,01) ≈ +80,66 mV/pH')
R(520, '(V\u0304 − 1570,5)', '(V − 1570,5)')
safe(append_text, P[520], ' Trong mã nguồn, độ dốc được lưu dưới dạng nghịch đảo PH_CALI_SLOPE = (9,18 − 4,01)/(1987,5 − 1570,5) ≈ 0,012398 pH/mV; hằng số PH_CALI_OFFSET (mặc định 0) cho phép chỉnh điểm không, và kết quả pH được giới hạn trong khoảng 0 – 14.')
OLD_FIG(521, 522, 523)
FIG(P[523], 'f44.png', '4.4', 'Lưu đồ hiệu chuẩn hai điểm và quy đổi điện áp sang pH', 15.0)

# ---- 4.5 ----
REPLP(525, [
    'Trong chế độ tự động, mỗi lần châm hóa chất là một liều có thời gian cố định: chương trình bật bơm tuần hoàn cùng một bơm hóa chất (bơm +pH hoặc bơm −pH, chỉ một trong hai) trong AUTO_PH_MIN_DOSE_SEC = 4 giây rồi tắt bơm hóa chất và để bơm tuần hoàn chạy tiếp để trộn. Như đã phân tích ở mục 2.4.5, chương trình không tính trước lượng hóa chất cần châm từ sai lệch pH mà lặp lại các liều cố định nhỏ. Chương trình cũng không rút ngắn liều khi pH gần giá trị đặt: việc tránh vượt quá giá trị đặt dựa vào vùng dừng ±0,20 pH và thời gian trộn dài giữa các liều (mục 4.6). Thể tích dung dịch và khối lượng hóa chất của mỗi liều được tính theo (3.6) với t = 4 s.'])
R(526, 'liều mỗi xung của bơm', 'liều mỗi lần châm (4 giây)')
R(526, 'Liều mỗi xung', 'Liều mỗi lần châm')
REPLP(527, [
    'Lưu đồ một chu kỳ châm được trình bày ở Hình 4.5. Trước khi bật bơm, chương trình kiểm tra ngăn hóa chất tương ứng có cạn hay không (ph_dec_empty hoặc ph_inc_empty); nếu cạn thì chuyển sang trạng thái ERROR và không bật bơm. Nếu không, chương trình bật đèn vàng, bơm tuần hoàn và bơm hóa chất cần dùng, đặt bơm hóa chất còn lại ở trạng thái tắt, rồi chuyển sang trạng thái DOSING. Trong lúc bơm, mỗi vòng lặp chương trình kiểm tra lại cảm biến mức; nếu ngăn đang dùng cạn thì dừng khẩn cấp mọi bơm. Khi đủ 4 giây, chương trình tắt bơm hóa chất, giữ bơm tuần hoàn chạy, cộng 4 giây vào tổng thời gian châm s_total_dose_sec, tăng bộ đếm chu kỳ s_cycle_count rồi chuyển sang trạng thái MIXING.'])
OLD_FIG(528, 529, 530)
FIG(P[530], 'f45.png', '4.5', 'Lưu đồ một chu kỳ châm hóa chất (trạng thái DOSING)', 15.0)

# ---- 4.6 ----
edit_table(T[35], {
    1: ['pH < 0 hoặc pH > 14 (giá trị không hợp lệ)', 'Dừng mọi bơm, bật đèn đỏ, chuyển sang ERROR với thông điệp "pH Sensor Error"'],
    2: ['pH > pH đặt + 0,20', 'Nếu ngăn −pH không cạn: bật bơm tuần hoàn và bơm −pH trong 4 s (DOSING); nếu cạn: ERROR "Can -pH Rong!"'],
    3: ['pH đặt − 0,20 ≤ pH ≤ pH đặt + 0,20', 'Vùng không châm: dừng bơm, bật đèn xanh, trạng thái COMPLETED và về màn hình chính'],
    4: ['pH < pH đặt − 0,20', 'Nếu ngăn +pH không cạn: bật bơm tuần hoàn và bơm +pH trong 4 s; nếu cạn: ERROR "Can +pH Rong!"'],
    5: ['Sau khi hoàn thành: pH lệch quá ±0,30 so với pH đặt', 'Khởi động chu kỳ mới: bật đèn vàng, trở lại COUNTDOWN 10 s'],
})
R(534, '[T4.17: đối chiếu các ngưỡng với code]', 'theo mã nguồn Auto_PH_Controller.cpp')
REPLP(535, [
    'Vùng không châm rộng ±0,20 pH quanh giá trị đặt (AUTO_PH_STOP_DEADBAND) tạo ra vùng chết, đóng vai trò hai ngưỡng trên và dưới của bộ điều khiển ON/OFF (mục 2.5.2): khi pH đã nằm trong vùng này, hệ thống không bơm nữa. Sau khi hoàn thành, hệ thống chỉ khởi động lại khi pH lệch quá ±0,30 pH (AUTO_PH_RESTART_DEADBAND), nên độ lệch 0,20 – 0,30 pH không làm bơm bật lại liên tục. Vì mỗi liều chỉ dùng một trong hai bơm hóa chất, hai hóa chất không bị châm ngược chiều nhau trong cùng một liều. Thời gian trộn 120 s và thời gian lắng 5 s trước khi đánh giá lại là biện pháp chính chống vọt lố: không chấp nhận kết quả đo khi hóa chất chưa kịp trộn đều [5]. Các tham số của chế độ tự động được tổng hợp ở Bảng 4.4.'])
edit_table(T[36], {
    1: [None, None, '7,00 – 8,00, mặc định 7,50 (lưu NVS); thử nghiệm với 7,4'],
    2: ['Thời gian bơm hóa chất mỗi liều (DOSING)', 'Thời gian chạy bơm tuần hoàn và một bơm hóa chất trong mỗi liều', '4 s (AUTO_PH_MIN_DOSE_SEC)'],
    3: ['Thời gian đếm ngược (COUNTDOWN)', 'Chờ trước lần đánh giá đầu tiên sau khi bật chế độ tự động', '10 s (AUTO_PH_COUNTDOWN_SEC)'],
    4: ['Thời gian trộn (MIXING)', 'Chỉ bơm tuần hoàn chạy sau mỗi liều', '120 s (AUTO_PH_MIX_SEC)'],
    5: ['Thời gian lắng (SETTLING)', 'Tắt mọi bơm trước khi đọc lại pH để đánh giá', '5 s (AUTO_PH_SETTLE_SEC)'],
    6: [None, 'Hoàn thành khi pH nằm trong vùng dừng; dừng khi chạm giới hạn châm; lỗi khi cạn hóa chất hoặc cảm biến pH lỗi', 'Vùng dừng ±0,20 pH; khởi động lại khi lệch quá ±0,30 pH'],
    9: ['Giới hạn số chu kỳ châm', 'Bảo vệ chống châm quá liều', '100 chu kỳ (AUTO_PH_MAX_CYCLES)'],
}, extra=[
    ['Giới hạn tổng thời gian châm', 'Bảo vệ chống châm quá liều (chạm trước giới hạn số chu kỳ)', '120 s (AUTO_PH_MAX_TOTAL_DOSE_SEC)'],
    ['Chu kỳ cập nhật cảm biến', 'sensors_update() được gọi trong vòng lặp chính', '1 s (SENSOR_PERIOD_MS)'],
])
REPLP(538, [
    'Một chu kỳ điều chỉnh gồm DOSING 4 s, MIXING 120 s và SETTLING 5 s, tức 129 s; lần đánh giá đầu tiên còn chịu thêm 10 s đếm ngược COUNTDOWN. Vì tổng thời gian châm bị giới hạn ở 120 s và mỗi liều dài 4 s nên một mẻ có tối đa 30 liều; giới hạn 100 chu kỳ vì vậy thực tế không bao giờ chạm tới trước giới hạn thời gian châm. Số liều cần thiết để đưa pH vào vùng không châm được đánh giá bằng thực nghiệm ở mục 5.4.'])
REPLP(539, [
    'Chế độ tự động được cài đặt dưới dạng máy trạng thái (Hình 4.6) với bảy trạng thái: IDLE (tắt), COUNTDOWN (đếm ngược 10 s), DOSING (bơm 4 s), MIXING (trộn 120 s), SETTLING (lắng 5 s), COMPLETED (hoàn thành) và ERROR (lỗi). Các đèn báo đi kèm: đèn vàng khi đang chạy, đèn xanh khi hoàn thành, đèn đỏ khi lỗi. Cách biểu diễn này cho thấy hai điểm thiết kế. Thứ nhất, không có đường đi trực tiếp từ DOSING về bước đánh giá: sau mỗi liều bắt buộc phải qua MIXING và SETTLING. Thứ hai, trong mọi vòng lặp, nếu pH tính được nằm ngoài 0 – 14 thì mọi bơm bị tắt và hệ thống vào ERROR; trạng thái ERROR chỉ thoát khi người dùng tắt rồi bật lại chế độ tự động.',
    'Khi bật chế độ tự động (auto_ph_enable(true)), hệ thống vào COUNTDOWN; khi tắt (auto_ph_enable(false)), mọi bơm dừng, đèn vàng tắt và hệ thống về IDLE; khi đổi giá trị pH đặt trong lúc đang chạy, các bơm hóa chất dừng, bộ đếm được xóa và hệ thống quay lại COUNTDOWN. Ở trạng thái COMPLETED, nếu pH lệch quá ±0,30 so với giá trị đặt thì chu kỳ mới được khởi động lại.'])
OLD_FIG(540, 541, 542)
FIG(P[542], 'f46.png', '4.6', 'Máy trạng thái của chế độ điều khiển tự động', 15.5)
R(543, 'mã giả tương ứng như sau:', 'đoạn mã tương ứng trích từ Auto_PH_Controller.cpp (đã rút gọn) như sau:')
for i in range(544, 559):
    del_par(P[i])
seq(P[558], CODE(AUTO_CODE))
OLD_FIG(559, 560, 561)
FIG(P[561], 'f47.png', '4.7', 'Lưu đồ đánh giá pH và quyết định hành động của chế độ tự động', 15.5)

# ---- 4.7 ----
REPLP(563, [
    'Chế độ thủ công cho phép người vận hành bật, tắt trực tiếp từng thiết bị, chủ yếu phục vụ việc kiểm tra và gỡ lỗi. Có hai đường điều khiển: các công tắc trên ba trang MAN1 – MAN3 của màn hình cảm ứng và lệnh POST /api/set của web; cả hai cuối cùng đều gọi app_toggle_set() trong tác vụ chính (mục 4.2). Các thiết bị điều khiển được liệt kê ở Bảng 4.5. Chương trình không có lệnh chạy bơm trong t giây: để đo lưu lượng bơm ở mục 5.5, người vận hành bật bơm, bấm giờ bằng đồng hồ rồi tắt bơm vào ống đong.'])
edit_table(T[37], {
    1: [None, 'Bật hoặc tắt GPIO17 (PUMP_CIRC)', None],
    2: [None, 'Bật hoặc tắt GPIO16 (PUMP_INC, bơm +pH)', None],
    3: [None, 'Bật hoặc tắt GPIO15 (PUMP_DEC, bơm −pH)', None],
    4: 'del',
    5: ['Tắt chế độ tự động', 'Dừng mọi bơm, tắt đèn vàng, quay về IDLE (nút trên màn hình hoặc /api/auto)', None],
}, extra=[
    ['Bật/tắt còi', 'GPIO7 (BUZZER); không tự bật khi có cảnh báo', 'Kiểm tra còi'],
    ['Bật/tắt đèn xanh, vàng, đỏ', 'GPIO18, GPIO1, GPIO2', 'Kiểm tra đèn báo'],
])
R(565, '[T4.15: đối chiếu với code]', 'theo mã nguồn main.c')
REPLP(566, [
    'Khi chuyển sang chế độ thủ công, chế độ tự động bị dừng (auto_ph_enable(false)) để hai nguồn lệnh không cùng điều khiển một bơm. Theo mã nguồn, các lệnh thủ công không có giới hạn thời gian và không có khóa liên động giữa hai bơm hóa chất: bơm chạy cho tới khi người vận hành tắt. Vì vậy việc bật bơm thủ công cần có người giám sát; giới hạn thời gian mỗi lần bơm và khóa không cho hai bơm hóa chất chạy đồng thời ở chế độ thủ công là điểm có thể bổ sung trong hướng phát triển.'])

# ---- 4.8 ----
safe(ins_after, P[568], 'được lưu trong bộ nhớ flash của ESP32-S3', ' dưới dạng chuỗi hằng trong web_ui.c (WEB_UI_INDEX_HTML, WEB_UI_WIFI_HTML, WEB_UI_CSS, WEB_UI_JS)')
safe(append_text, P[568], ' Máy chủ dùng esp_http_server và lắng nghe trên cổng 80.')
edit_table(T[38], {
    1: ['/, /wifi, /app.css, /app.js', None, 'Trang giao diện, trang cấu hình Wi-Fi, CSS và JavaScript (nhúng trong web_ui.c)'],
    2: ['/api/status, /api/sensors, /api/devices', None, 'Trả về pH, nhiệt độ, lưu lượng, mức các ngăn, trạng thái bơm, đèn, còi và chế độ tự động'],
    3: ['/api/set', None, 'Bật/tắt một thiết bị: {"id": n, "on": 0|1}'],
    4: ['/api/setpoint, /api/measure', None, 'Đặt giá trị pH (700 – 800, tức pH × 100); kích hoạt phép đo'],
    5: ['/api/auto, /api/snooze, /api/ready', None, 'Bật/tắt chế độ tự động; tạm tắt cảnh báo 5 phút; xác nhận trang SETUP'],
}, extra=[
    ['/api/config, /api/wifi/status, /api/wifi/scan', 'GET/POST', 'Đọc/ghi cấu hình Wi-Fi STA, xem trạng thái kết nối, quét mạng'],
    ['/api/auto/cfg', 'GET/POST', 'Đọc/ghi tham số chế độ tự động trong NVS (hiện chưa được auto_ph_loop sử dụng)'],
    ['Mọi đường dẫn khác', 'GET', 'Captive portal: chuyển hướng HTTP 302 tới http://192.168.4.1/wifi'],
])
R(570, '[T4.12: liệt kê đúng endpoint trong code]', 'web_api.c')
REPLP(571, [
    'Trang web cập nhật số liệu theo kiểu hỏi vòng (polling): JavaScript dùng fetch và setInterval gửi GET /api/status mỗi 1 giây (trang cấu hình Wi-Fi hỏi /api/wifi/status mỗi 2 giây); máy chủ không chủ động đẩy dữ liệu xuống. Vì số liệu đi qua mạng Wi-Fi và trình duyệt, giá trị trên web có độ trễ so với màn hình TFT tại chỗ; độ trễ này được đo ở mục 5.8. Hàm xử lý lệnh bật/tắt thiết bị được trích ở khung bên dưới.'])
CS(T[39], 0, 0, SET_CODE, code=True)
last = seq(T[39]._tbl, [
    S('Hàm h_set không điều khiển bơm trực tiếp: sau khi kiểm tra tham số, nó chỉ đưa lệnh vào hàng đợi (net_post_cmd) rồi trả về {"ok":true}; lệnh sai tham số bị trả về 400 và khi hàng đợi đầy trả về 503. Tác vụ chính lấy lệnh ra bằng net_poll_cmd() và gọi app_toggle_set() (Hình 4.8). Các thiết bị có mã id từ 0 đến 6 (pump_circ, pump_ph_up, pump_ph_down, buzzer, light_red, light_green, light_yellow); cùng cơ chế hàng đợi còn có các lệnh đặc biệt SETPOINT (100), MEASURE (101), AUTO_ENABLE (102), SETUP_READY (103) và ALERT_SNOOZE (104). Xác thực Basic đã được cài đặt sẵn (WEB_AUTH_ENABLE) nhưng đang tắt vì các thiết bị kết nối vào mạng AP của hệ thống được coi là tin cậy; cần bật khi dùng qua mạng router.')])
FIG(last, 'f410.png', '4.8', 'Luồng xử lý lệnh từ web tới tác vụ chính', 15.5)

# ---- 4.9 ----
REPLP(573, [
    'Wi-Fi hoạt động ở chế độ APSTA (tệp wifi_mgr.c). Phần AP luôn phát mạng có tên PoolCtrl-XXXX (XXXX là hai byte cuối của địa chỉ MAC), bảo mật WPA2, kênh 1, tối đa 4 thiết bị, địa chỉ 192.168.4.1/24; mật khẩu và thông tin mạng router (STA) được khai báo trong net_config.h (Bảng 3.9). Máy chủ DHCP của AP cấp cho điện thoại địa chỉ DNS là chính ESP32-S3 và tùy chọn 114 (địa chỉ captive portal). Máy chủ DNS chạy trên UDP cổng 53 trả lời mọi truy vấn loại A bằng địa chỉ AP (TTL 60 s) và các loại truy vấn khác bằng bản tin rỗng, còn web server chuyển hướng (HTTP 302) mọi đường dẫn lạ tới http://192.168.4.1/wifi. Nhờ vậy khi điện thoại kết nối vào mạng của hệ thống, trang cấu hình tự mở như một captive portal; người dùng cũng có thể mở trình duyệt tới 192.168.4.1.'])
last = REPLP(574, [
    'Phần STA dùng thông tin lưu trong NVS (namespace wifi); ở lần khởi động đầu tiên, giá trị mặc định trong net_config.h được ghi vào NVS, sau đó đổi được từ trang /wifi (quét mạng bằng /api/wifi/scan, lưu bằng /api/config); địa chỉ IP lấy bằng DHCP. Khi mất kết nối, một bộ hẹn giờ FreeRTOS thử lại theo quy tắc: lần đầu sau 500 ms, sau đó 2000·(n − 1) ms với n < 12, và từ lần thứ 12 trở đi cứ 20 s một lần (Hình 4.9). Việc quét mạng chạy bất đồng bộ với thời gian chờ tối đa 15 s (tối đa 20 mạng), và Wi-Fi được đặt WIFI_PS_NONE (tắt tiết kiệm điện) để web phản hồi nhanh. Khi điện thoại ra khỏi vùng phủ sóng hoặc STA mất kết nối, các chức năng đo và điều khiển vẫn chạy bình thường vì không phụ thuộc vào Wi-Fi; người vận hành theo dõi trên màn hình tại chỗ. Các thành phần ESP-IDF dùng cho Wi-Fi được ghi ở Bảng 4.1.'])
FIG(last, 'f411.png', '4.9', 'Khởi tạo Wi-Fi AP+STA và xử lý sự kiện kết nối', 12.0)

# ---- 4.10 ----
edit_table(T[40], {
    1: ['Giới hạn số chu kỳ và tổng thời gian châm', 's_cycle_count ≥ 100 hoặc s_total_dose_sec ≥ 120 s (kiểm tra ở cuối SETTLING)', 'Dừng mọi bơm, đèn xanh sáng, thông điệp "Dat gioi han châm!", chuyển COMPLETED và về màn hình chính'],
    2: ['Mỗi liều chỉ dùng một bơm hóa chất (chế độ tự động)', 'Mỗi liều DOSING chỉ bật một trong hai bơm +pH hoặc −pH cùng bơm tuần hoàn', 'Bơm hóa chất còn lại được đặt tắt; khóa này không áp dụng cho lệnh thủ công'],
    3: ['Phát hiện cạn hóa chất', 'Cảm biến mức ngăn +pH hoặc −pH báo cạn (điện áp dưới 150 mV) trước hoặc trong lúc bơm', 'Không bắt đầu liều hoặc dừng khẩn cấp; đèn đỏ; ERROR "Can -pH Rong!", "Can +pH Rong!" hoặc "Can hoa chat bi can!"'],
    4: ['Phát hiện cảm biến pH lỗi', 'pH tính được nhỏ hơn 0 hoặc lớn hơn 14 (lớp bảo vệ dự phòng, xem nhận xét bên dưới)', 'Tắt mọi bơm, đèn đỏ sáng, ERROR "pH Sensor Error"'],
    5: [None, 'Điện thoại rời mạng hoặc kết nối STA bị mất', 'Thuật toán tự động chạy trên ESP32-S3 nên không bị ảnh hưởng; Wi-Fi STA tự thử lại; vẫn điều khiển được tại chỗ trên màn hình'],
}, extra=[
    ['Cảnh báo trên giao diện (không dừng bơm)', 'pH lệch quá ±0,30 so với giá trị đặt; không có lưu lượng khi bơm tuần hoàn bật; ngăn trộn tràn; ngăn hóa chất cạn', 'Luân phiên trang chủ và trang cảnh báo mỗi 5 s; tạm tắt 5 phút bằng nút X hoặc /api/snooze'],
])
R(578, '[T4.15: đối chiếu với code]', 'theo mã nguồn')
REPLP(579, [
    'Giới hạn số chu kỳ và tổng thời gian châm. Đây là lớp bảo vệ cuối cùng trước việc châm quá liều. Dù pH đo sai hoặc giá trị đặt không thể đạt, tổng thời gian bơm hóa chất trong một mẻ không vượt quá 120 s (30 liều × 4 s), tức không quá Q·120 mL dung dịch với Q là lưu lượng của bơm (mL/s). Giới hạn 100 chu kỳ đứng sau giới hạn thời gian và thực tế không bao giờ chạm tới. Khi chạm giới hạn, hệ thống dừng bơm và báo hoàn thành kèm thông điệp "Dat gioi han châm!".'])
REPLP(580, [
    'Mỗi liều chỉ dùng một bơm hóa chất. Ở chế độ tự động, chương trình luôn bật đúng một bơm hóa chất (cùng bơm tuần hoàn) cho mỗi liều và đặt bơm còn lại ở trạng thái tắt, nên dung dịch tăng pH và giảm pH không bị châm cùng lúc làm trung hòa nhau. Khóa này chỉ có ở chế độ tự động; ở chế độ thủ công, người vận hành tự chịu trách nhiệm (mục 4.7).'])
REPLP(581, [
    'Xử lý cạn hóa chất và cảm biến lỗi. Cảm biến mức của các ngăn là cảm biến tương tự: điện áp dưới 150 mV (SENSOR_LEVEL_THRESHOLD_MV) nghĩa là ngăn hóa chất cạn. Chương trình kiểm tra ngăn tương ứng trước khi bắt đầu một liều (ERROR "Can -pH Rong!" hoặc "Can +pH Rong!") và kiểm tra lại trong lúc bơm (dừng khẩn cấp, "Can hoa chat bi can!"), vì bơm khô vừa không đưa được hóa chất vào vừa làm mòn ống bơm. Với cảm biến pH, nếu pH tính được nằm ngoài 0 – 14, mọi bơm bị tắt, đèn đỏ sáng và hệ thống vào ERROR với thông điệp "pH Sensor Error". Tuy nhiên, hàm ph_sensor_read_full() đã giới hạn kết quả trong khoảng 0 – 14 nên điều kiện này chỉ là lớp bảo vệ dự phòng; để phát hiện rút đầu nối hoặc đứt dây, cần kiểm tra thêm điện áp thô (hướng phát triển).'])
REPLP(582, [
    'Xử lý mất kết nối. Toàn bộ thuật toán tự động chạy trên ESP32-S3 nên việc điện thoại ngắt kết nối không ảnh hưởng tới chế độ tự động đang chạy; Wi-Fi STA tự thử kết nối lại theo bộ hẹn giờ (mục 4.9) và màn hình TFT vẫn điều khiển được tại chỗ. Cần lưu ý chương trình không đặt giới hạn thời gian cho bơm bật thủ công (mục 4.7): nếu người dùng bật bơm từ web rồi mất kết nối, bơm vẫn chạy cho tới khi có lệnh tắt, vì vậy nút dừng khẩn cấp phần cứng là biện pháp bảo vệ cuối cùng.'])
OLD_FIG(583, 584, 585)
last = FIG(P[585], 'f48.png', '4.10', 'Lưu đồ các điều kiện bảo vệ trong auto_ph_loop', 15.0)

# ---- 4.11 (new) ----
els = [H2('4.11. Tổ chức mã nguồn, giao diện cảm ứng TFT và lưu trữ NVS'),
       H3('4.11.1. Tổ chức mã nguồn'),
       S('Mã nguồn nằm trong thư mục src, viết bằng C (riêng bộ điều khiển tự động viết bằng C++) trên ESP-IDF và gồm các mô-đun ở Bảng 4.8.')]
last = seq(last, els)
last = TABLE(last, '4.8', 'Các mô-đun của mã nguồn', ['Tệp', 'Chức năng chính', 'Liên quan'], [
    ['main.c', 'app_main, vòng lặp 20 ms, trình điều khiển TFT ILI9341 và cảm ứng XPT2046, điều hướng 16 trang, cảnh báo, app_toggle_set()', 'Mục 4.2, 4.11'],
    ['Auto_PH_Controller.cpp, .h', 'Máy trạng thái của chế độ tự động, các tham số, cấu hình lưu NVS', 'Mục 4.5, 4.6'],
    ['sensors.c, .h', 'Đọc pH, mức ngăn (ADC1), lưu lượng YF-S201, DS18B20; khởi tạo bơm, đèn, còi', 'Mục 4.3, 4.4'],
    ['net.c, .h', 'Hàng đợi lệnh từ web sang tác vụ chính; sao chép trạng thái dùng chung', 'Mục 4.2, 4.8'],
    ['web_api.c, .h', 'Máy chủ HTTP, các endpoint, bộ phân tích JSON tối giản', 'Mục 4.8'],
    ['web_ui.c, .h', 'HTML, CSS và JavaScript nhúng dưới dạng chuỗi hằng', 'Mục 4.8'],
    ['wifi_mgr.c, .h', 'Wi-Fi AP+STA, thử kết nối lại, quét mạng, lưu thông tin STA', 'Mục 4.9'],
    ['dns_server.c, .h', 'Máy chủ DNS cho captive portal', 'Mục 4.9'],
    ['net_config.h', 'Cấu hình mặc định của AP và STA (khai báo SSID, mật khẩu)', 'Mục 4.9'],
    ['ui_assets.h, ui_data.c, ui_images.c, ui_popup.h', 'Ảnh 16 trang giao diện TFT, bảng thành phần cảm ứng và hộp thoại xác nhận', 'Mục 4.11'],
], [2300, 5072, 1700])
last = seq(last, [
    H3('4.11.2. Giao diện cảm ứng TFT'),
    S('Màn hình TFT hiển thị 16 trang ảnh dựng sẵn lưu trong flash (Bảng 4.9); khi chạm, chương trình xác định thành phần được chạm và cập nhật các trường số liệu trên trang. Quá trình đọc cảm ứng được thể hiện ở Hình 4.11: chương trình đọc điện áp XPT2046 qua SPI, lấy trung vị của 5 lần đọc (median5), chỉ chấp nhận khi áp suất Z lớn hơn ngưỡng TOUCH_Z_MIN (100); hai mẫu hợp lệ liên tiếp xác nhận một lần chạm và ba mẫu rỗng liên tiếp xác nhận nhả tay. Tọa độ thô được đổi sang tọa độ màn hình theo hiệu chuẩn hai điểm lưu trong NVS (namespace touch_cal), sau đó hàm handle_tap(x, y) xử lý theo trang đang hiển thị.'),
])
last = FIG(last, 'f49.png', '4.11', 'Lưu đồ đọc và xử lý thao tác cảm ứng', 15.5)
last = seq(last, [
    S('Sau khi khởi động, màn hình vào trang SETUP; khi sẵn sàng, chương trình chuyển sang trang chủ P0, chạm vào màn hình để sang trang chọn chế độ P1, từ đó đi tới chế độ tự động (AUTO), thủ công (MAN) hoặc phép đo pH (MEASURE). Trang AUTO1 có thanh trượt giá trị pH đặt trong khoảng 7,00 – 8,00; sau khi người dùng thả thanh trượt 2 s, hộp thoại xác nhận xuất hiện, bấm OK thì giá trị đặt được lưu vào NVS (namespace setpoint, khóa sp), chế độ tự động được bật và bắt đầu đếm ngược. Lệnh MEASURE hiển thị trang TIMER trong 30 s (MEASURE_MS), sau đó đọc cảm biến và quay lại trang trước. Nếu không có thao tác trong 60 s (IDLE_TIMEOUT_MS), màn hình tự về trang chủ, trừ khi chế độ tự động đang chạy hoặc đang ở trang SETUP, TIMER, trang cảnh báo hay hộp thoại.'),
])
last = TABLE(last, '4.9', 'Các trang của giao diện cảm ứng TFT', ['Trang', 'Ý nghĩa', 'Thao tác'], [
    ['SETUP', 'Trang khởi động, chờ xác nhận sẵn sàng', 'Nút trên màn hình hoặc /api/ready'],
    ['P0', 'Trang chủ: pH, nhiệt độ, trạng thái', 'Chạm để vào P1'],
    ['P1', 'Trang chọn chế độ', 'Chọn AUTO, MANUAL hoặc MEASURE'],
    ['AUTO1 – AUTO3', 'Nhóm trang của chế độ tự động; AUTO1 có thanh trượt giá trị pH đặt', 'Kéo thanh trượt, xác nhận bằng hộp thoại, bật/tắt chế độ tự động'],
    ['MAN1 – MAN3', 'Nhóm trang của chế độ thủ công', 'Công tắc bơm tuần hoàn, +pH, −pH, còi, ba đèn'],
    ['TIMER', 'Đếm 30 s khi thực hiện lệnh đo pH', 'Tự quay lại trang trước'],
    ['ALERT0 – ALERT5', 'Sáu trang cảnh báo', 'Nút X để tạm tắt 5 phút'],
], [2000, 3772, 3300])
last = seq(last, [
    H3('4.11.3. Cảnh báo'),
    S('Hàm alert_active() kiểm tra sáu điều kiện ở Bảng 4.10 trên số liệu cảm biến đã lưu đệm. Khi có cảnh báo, home_cycle() luân phiên trang chủ và trang cảnh báo, mỗi trang 5 s (HOME_SHOW_MS, ALERT_SHOW_MS); người dùng tạm tắt cảnh báo 5 phút (ALERT_SNOOZE_MS) bằng nút X trên màn hình hoặc lệnh /api/snooze. Các cảnh báo này chỉ hiển thị và không tự dừng bơm; việc dừng bơm do máy trạng thái của chế độ tự động đảm nhiệm (mục 4.10).'),
])
last = TABLE(last, '4.10', 'Các cảnh báo trên giao diện', ['Mã', 'Cảnh báo', 'Điều kiện'], [
    ['0', 'pH cao', 'pH lớn hơn pH đặt 0,30 (ALERT_PH_OFFSET)'],
    ['1', 'pH thấp', 'pH nhỏ hơn pH đặt 0,30'],
    ['2', 'Không có lưu lượng', 'Bơm tuần hoàn đang bật và lưu lượng nhỏ hơn 0,5 L/phút'],
    ['3', 'Ngăn trộn tràn', 'Điện áp cảm biến mức ngăn trộn từ 150 mV trở lên'],
    ['4', 'Hết hóa chất +pH', 'Điện áp cảm biến mức ngăn +pH dưới 150 mV'],
    ['5', 'Hết hóa chất −pH', 'Điện áp cảm biến mức ngăn −pH dưới 150 mV'],
], [900, 2600, 5572])
last = seq(last, [
    H3('4.11.4. Lưu trữ cấu hình trong NVS'),
    S('Các thông tin cần giữ lại khi mất điện được lưu trong phân vùng nvs của flash (Bảng 4.11). Lưu ý rằng tham số của chế độ tự động trong namespace auto_ph có thể được đọc/ghi qua /api/auto/cfg nhưng hiện máy trạng thái auto_ph_loop dùng các hằng số ở Bảng 4.4 chứ chưa dùng các giá trị này.'),
])
last = TABLE(last, '4.11', 'Dữ liệu lưu trong NVS', ['Namespace', 'Khóa', 'Nội dung'], [
    ['touch_cal', 'cal', 'Hệ số hiệu chuẩn cảm ứng hai điểm (khối nhị phân)'],
    ['setpoint', 'sp', 'Giá trị pH đặt × 100 (700 – 800), mặc định 750'],
    ['auto_ph', 'dose_inc, dose_dec, mix, stop_x100, rst_x100', 'Tham số chế độ tự động (cấu hình qua /api/auto/cfg)'],
    ['wifi', 'ssid, pass', 'Tên mạng và mật khẩu của kết nối STA'],
], [1800, 3000, 4272])

# ---- conclusion ----
R(586, '4.11.', '4.12.')
REPLP(587, [
    'Chương 4 đã trình bày phần mềm của hệ thống, được viết bằng C/C++ trên ESP-IDF và phát triển trên VS Code với PlatformIO, không dùng thư viện ngoài. Chương trình có một tác vụ chính chạy vòng lặp 20 ms cùng các thành phần nền cho web, DNS và Wi-Fi; mọi lệnh từ web đi qua hàng đợi để chỉ tác vụ chính điều khiển thiết bị. pH được đo bằng 64 mẫu ADC, lọc trung bình cắt tỉa và EMA thích nghi, hiệu chuẩn hai điểm (pH 4,01 và 9,18) và chỉ được đo khi các bơm đã dừng. Chế độ tự động là máy trạng thái COUNTDOWN – DOSING – MIXING – SETTLING: mỗi liều bơm cố định 4 s, trộn 120 s, lắng 5 s rồi đánh giá lại với vùng dừng ±0,20 pH, vùng khởi động lại ±0,30 pH và giới hạn tổng thời gian châm 120 s; chế độ thủ công phục vụ kiểm tra, gỡ lỗi và đo lưu lượng. Web server esp_http_server cùng Wi-Fi AP+STA và captive portal cho phép giám sát, điều khiển từ điện thoại, song song với giao diện cảm ứng TFT gồm 16 trang. Các cơ chế bảo vệ gồm giới hạn chu kỳ và thời gian châm, mỗi liều một bơm hóa chất, phát hiện cạn hóa chất, kiểm tra cảm biến pH và xử lý mất kết nối. Các tham số ở Bảng 4.4 sẽ được kiểm chứng bằng thực nghiệm ở Chương 5.'])

# =============== CHAPTER 5 ===============
R(654, 'sau mỗi cửa sổ đọc', 'sau mỗi lần đánh giá (cuối COUNTDOWN hoặc SETTLING)')
R(671, 'Dùng lệnh chạy bơm trong 60 giây ở chế độ thủ công', 'Ở chế độ thủ công, bật bơm bằng công tắc rồi tắt sau đúng 60 giây (bấm đồng hồ)')
R(674, 'giá trị Q được nhập vào chương trình ở Bảng 4.4', 'giá trị Q dùng để quy đổi liều 4 giây sang thể tích dung dịch (Bảng 4.4); chương trình không dùng Q trong điều khiển')
R(676, 'Cho bơm chạy lần lượt', 'Bật bơm thủ công (bấm giờ) lần lượt')
R(676, 'nên phép thử này cho biết thời gian bơm tối thiểu tmin hợp lý', 'nên phép thử này cho biết liều 4 s của chế độ tự động có đủ chính xác hay không')
R(679, ' và khóa liên động', ' và kiểm tra khóa liên động')
safe(ins_after, P[680], 'để kiểm tra hệ thống có chặn hay không.', ' Theo mã nguồn, ở chế độ thủ công hệ thống không chặn bơm thứ hai (mục 4.7), nên kết quả mong đợi là cả hai bơm cùng chạy; phép thử nhằm xác nhận hành vi này.')
R(718, 'ba khoảng: cửa sổ đọc pH 60 giây, thời gian chờ hòa trộn và thời gian bơm',
  'các khoảng thời gian cố định của mỗi chu kỳ: đếm ngược 10 giây (chỉ lần đầu), bơm 4 giây, trộn 120 giây và lắng 5 giây, tức khoảng 129 giây cho mỗi liều')
R(738, 'đọc pH trong cửa sổ 60 giây có lấy trung bình', 'đọc pH bằng 64 mẫu ADC, lọc trung bình cắt tỉa và EMA thích nghi')
R(738, 'điều khiển bơm theo thời gian', 'điều khiển bơm theo liều cố định 4 giây')
R(738, 'điện thoại kết nối trực tiếp vào mạng Wi-Fi do ESP32-S3 phát', 'điện thoại kết nối vào mạng Wi-Fi do ESP32-S3 phát (AP+STA), cùng giao diện cảm ứng TFT tại chỗ')
edit_table(T[56], {6: [None, None, 'Quan sát: đếm ngược 10 s, bơm 4 s, trộn 120 s, lắng 5 s, đọc lại pH', None]})
edit_table(T[60], {
    1: ['Chạy chế độ tự động với giá trị đặt không thể đạt để chạm giới hạn thời gian châm', 'Sau tổng 120 s bơm hóa chất: dừng bơm, đèn xanh, thông điệp giới hạn châm', None],
    2: [None, 'Cả hai bơm cùng chạy (không có khóa liên động ở chế độ thủ công)', None],
    3: [None, 'Theo mã nguồn, pH bị giới hạn trong 0 – 14 nên có thể không báo lỗi; ghi lại hành vi thực tế', None],
    4: [None, 'Không dừng: châm +pH theo bình thường, màn hình hiển thị cảnh báo pH thấp', None],
    5: [None, 'Không bắt đầu liều (hoặc dừng khẩn cấp nếu đang bơm), đèn đỏ, ERROR "Can ... Rong!"', None],
    6: [None, 'Bơm vẫn chạy cho tới khi có lệnh tắt; chế độ tự động không bị ảnh hưởng', None],
})

def RS(sub, old, new):
    for p in P:
        if sub in p.text:
            return safe(repl, p, old, new)
    errs.append(('RS', sub, 'paragraph not found'))


RS('Xác định đường đặc tính của chuỗi đo pH theo (4.2)', 'theo (4.2)', 'theo (4.4)')
RS('Xây dựng đường cong thực nghiệm pH theo khối lượng hóa chất', 'liều mỗi xung của bơm', 'liều mỗi lần châm của bơm')
RS('Nhận xét. [G5.65', 'liều mỗi xung của bơm', 'liều mỗi lần châm của bơm')

RS('ghi theo màn hình thật [T4.05', '[T4.05: liệt kê đúng các màn hình]', '(16 trang trong ui_assets.h, mục 4.11.2)')

# ---- Appendix D ----
CS(T[67], 0, 0, ['/* sensors.c */'] + BUSY_CODE + [''] + PH_CODE + ['', '/* Auto_PH_Controller.cpp */'] + AUTO_CODE + ['', '/* web_api.c */'] + SET_CODE, code=True)

d.save(OUT_DOC)
print('saved', OUT_DOC)
print('ERRORS', len(errs))
for e in errs:
    print(e)
