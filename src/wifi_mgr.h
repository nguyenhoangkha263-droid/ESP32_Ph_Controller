/* Quan ly Wi-Fi: AP + STA dual mode, luu cau hinh vao NVS, quet mang bat dong bo */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define WIFI_MGR_SCAN_MAX 20

typedef struct {
    char ssid[33];
    int8_t rssi;
    bool open; /* mang khong mat khau */
} wifi_mgr_ap_t;

typedef struct {
    bool sta_configured;
    bool sta_connected;
    bool sta_connecting;
    char sta_ssid[33];
    char sta_ip[16];
    int8_t rssi; /* chi hop le khi sta_connected */
    char ap_ssid[33];
    char ap_ip[16];
    int ap_clients;
} wifi_mgr_status_t;

/* Khoi tao NVS, netif, Wi-Fi AP+STA. Tu ket noi STA neu da co cau hinh. AP luon duoc duy tri. */
void wifi_mgr_start(void);

/* Luu SSID/password STA vao NVS va ket noi lai (khong block). Mat khau rong = mang mo. */
esp_err_t wifi_mgr_set_sta(const char *ssid, const char *pass);

/* Bat dau quet (khong block). Ket qua lay bang wifi_mgr_scan_get(). */
esp_err_t wifi_mgr_scan_start(void);

/* Tra ve so mang da copy vao out; *scanning = true neu dang quet */
int wifi_mgr_scan_get(wifi_mgr_ap_t *out, int max, bool *scanning);

void wifi_mgr_get_status(wifi_mgr_status_t *st);

/* Dia chi IPv4 cua AP (network byte order, cung dinh dang lwip) */
uint32_t wifi_mgr_ap_ip(void);
