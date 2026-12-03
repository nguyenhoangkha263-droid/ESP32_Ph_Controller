/* Cau hinh Wi-Fi + Web Server */
#pragma once

/* Wi-Fi STA: Ket noi vao mang Wi-Fi nha */
#define WIFI_SSID "KHANH NGOC T2"
#define WIFI_PASS "0888976688"

/* Cau hinh IP Tinh (Static IP) trong mang nha:
 * 0: De router tu cap IP qua DHCP (DONG BO CHO CA NHA VA KHI MANG DI NOI KHAC):
 *    - Router o bat ky dau (nha ban, truong hoc, quan cafe, phat 4G) se tu cap 1 IP hop le.
 *    - Tranh trung IP 100%, tu thich ung voi moi dai mang (192.168.1.x, 192.168.0.x, 10.x.x.x, 172.x.x.x).
 *    - IP duoc in ngay tren man hinh TFT o dong "STA: http://..." de nhin va ket noi.
 * 1: Co dinh dia chi IP theo STA_STATIC_IP */
#define STA_STATIC_IP_ENABLE 0
#define STA_STATIC_IP        "192.168.1.200"
#define STA_STATIC_GW        "192.168.1.1"
#define STA_STATIC_NETMASK   "255.255.255.0"
#define STA_STATIC_DNS       "192.168.1.1"

/* Wi-Fi AP do ESP32 phat: SSID = AP_SSID_PREFIX-XXXX (XXXX = 2 byte cuoi MAC).
 * Client noi vao AP duoc tin cay (khong hoi mat khau web) nen AP_PASS phai la WPA2 (>= 8 ky tu).
 * AP_STATIC_IP: Dia chi IP mac dinh khi bat truc tiep vao Wi-Fi cua ESP (ESP local: 192.168.4.1) */
#define AP_SSID_PREFIX "PoolCtrl"
#define AP_PASS        "12345678"
#define AP_STATIC_IP   "192.168.4.1"
#define AP_CHANNEL     1
#define AP_MAX_CONN    4

/* Xac thuc mat khau web (HTTP Basic Auth):
 * 0: Tat xac thuc -> dien thoai noi vao Wi-Fi nha hoac AP deu vao dieu khien truc tiep 100%, khong bi loi 401
 * 1: Bat xac thuc (yeu cau dang nhap WEB_USER / WEB_PASS) */
#define WEB_AUTH_ENABLE 0
#define WEB_USER "admin"
#define WEB_PASS "Pool@2026"

#define WEB_PORT 80
