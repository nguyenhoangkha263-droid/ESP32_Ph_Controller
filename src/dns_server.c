#include "dns_server.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

#include "wifi_mgr.h"

#define DNS_PORT 53
#define DNS_BUF  256

static void dns_task(void *arg)
{
    (void)arg;
    int sock = -1;
    uint8_t buf[DNS_BUF + 16];

    for (;;) {
        if (sock < 0) {
            uint32_t ap_ip = wifi_mgr_ap_ip();
            if (!ap_ip) {
                vTaskDelay(pdMS_TO_TICKS(500));
                continue;
            }
            sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
            if (sock < 0) {
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }

            /* Dat timeout cho recvfrom de khong bao gio bi block vo han */
            struct timeval tv = {.tv_sec = 1, .tv_usec = 0};
            setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

            struct sockaddr_in a = {0};
            a.sin_family = AF_INET;
            a.sin_port = htons(DNS_PORT);
            a.sin_addr.s_addr = ap_ip; /* chi lang nghe tren giao dien AP */
            if (bind(sock, (struct sockaddr *)&a, sizeof(a)) < 0) {
                close(sock);
                sock = -1;
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
        }

        struct sockaddr_in from;
        socklen_t fl = sizeof(from);
        int n = recvfrom(sock, buf, DNS_BUF, 0, (struct sockaddr *)&from, &fl);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                /* Timeout binh thuong -> nhuong CPU va tiep tuc */
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }
            /* Loi socket that su -> dong socket de tao lai sau */
            close(sock);
            sock = -1;
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        if (n < 12) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        /* Header: QR=0 (truy van), QDCOUNT = 1 */
        if ((buf[2] & 0x80) || buf[4] != 0 || buf[5] != 1) {
            continue;
        }
        /* Bo qua QNAME de toi cuoi cau hoi */
        int p = 12;
        while (p < n && buf[p] != 0) {
            p += buf[p] + 1;
        }
        p += 1; /* byte 0 ket thuc */
        if (p + 4 > n) {
            continue;
        }
        uint16_t qtype = (uint16_t)(buf[p] << 8 | buf[p + 1]);
        int qend = p + 4;

        /* Tao phan hoi tren cung buffer: giu header + cau hoi */
        buf[2] = 0x81; /* QR=1, RD=1 */
        buf[3] = 0x80; /* RA=1, RCODE=0 */
        buf[6] = 0;
        buf[7] = (qtype == 1) ? 1 : 0; /* ANCOUNT: chi tra loi A; AAAA... -> rong de client dung IPv4 */
        buf[8] = buf[9] = buf[10] = buf[11] = 0;
        int len = qend;
        if (qtype == 1) {
            uint32_t ip = wifi_mgr_ap_ip();
            static const uint8_t ans[] = {0xC0, 0x0C, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x3C, 0x00, 0x04};
            memcpy(buf + len, ans, sizeof(ans));
            len += sizeof(ans);
            memcpy(buf + len, &ip, 4);
            len += 4;
        }
        sendto(sock, buf, len, 0, (struct sockaddr *)&from, fl);
        vTaskDelay(pdMS_TO_TICKS(5)); /* Nhuong CPU sau khi tra loi */
    }
}

void dns_server_start(void)
{
    /* Uu tien 2 de khong chiem dung CPU cua UI va Task chinh */
    xTaskCreate(dns_task, "dns", 4096, NULL, 2, NULL);
}
