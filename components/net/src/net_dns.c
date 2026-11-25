/* Tiny captive-portal DNS server (setup mode). TARGET ONLY. */
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

#include "net_priv.h"

static const char *TAG = "net_dns";

#define DNS_PORT  53
#define DNS_MAX   512
#define AP_IP_B0  192
#define AP_IP_B1  168
#define AP_IP_B2  4
#define AP_IP_B3  1

static TaskHandle_t s_task;

/* Build the reply in place. Returns the reply length, 0 = ignore the packet. */
static int dns_reply(uint8_t *p, int n)
{
    if (n < 12 || n > DNS_MAX - 16) {
        return 0;
    }
    uint16_t flags = (uint16_t)((p[2] << 8) | p[3]);
    uint16_t qd = (uint16_t)((p[4] << 8) | p[5]);
    if ((flags & 0x8000) || ((flags >> 11) & 0xF) != 0 || qd < 1) {
        return 0;                       /* a response, or not a standard query */
    }
    int i = 12;                         /* walk the first question name */
    while (i < n && p[i] != 0) {
        if ((p[i] & 0xC0) != 0) {
            return 0;                   /* compression in a question: not expected */
        }
        i += p[i] + 1;
    }
    i++;                                /* root label */
    if (i + 4 > n) {
        return 0;
    }
    uint16_t qtype = (uint16_t)((p[i] << 8) | p[i + 1]);
    uint16_t qclass = (uint16_t)((p[i + 2] << 8) | p[i + 3]);
    if (qtype != 1 || qclass != 1) {
        return 0;                       /* only IN A is answered */
    }
    int end = i + 4;                    /* end of the first question; drop anything after it */
    p[2] = 0x81;                        /* QR, RD copied as set, RA */
    p[3] = 0x80;
    p[4] = 0; p[5] = 1;                 /* QDCOUNT 1 */
    p[6] = 0; p[7] = 1;                 /* ANCOUNT 1 */
    p[8] = p[9] = p[10] = p[11] = 0;    /* NS, AR 0 */
    static const uint8_t ans[] = {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 30, 0, 4,
                                  AP_IP_B0, AP_IP_B1, AP_IP_B2, AP_IP_B3};
    memcpy(p + end, ans, sizeof ans);
    return end + (int)sizeof ans;
}

static void dns_task(void *arg)
{
    (void)arg;
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    if (s < 0) {
        ESP_LOGE(TAG, "socket failed");
        s_task = NULL;
        vTaskDelete(NULL);
        return;
    }
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(DNS_PORT), .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (bind(s, (struct sockaddr *)&a, sizeof a) != 0) {
        ESP_LOGE(TAG, "bind failed");
        close(s);
        s_task = NULL;
        vTaskDelete(NULL);
        return;
    }
    static uint8_t buf[DNS_MAX];        /* one task, one buffer */
    for (;;) {
        struct sockaddr_in from;
        socklen_t fl = sizeof from;
        int n = recvfrom(s, buf, sizeof buf, 0, (struct sockaddr *)&from, &fl);
        if (n <= 0) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        int m = dns_reply(buf, n);
        if (m > 0) {
            sendto(s, buf, m, 0, (struct sockaddr *)&from, fl);
        }
    }
}

esp_err_t net_dns_start(void)
{
    if (s_task) {
        return ESP_OK;
    }
    return xTaskCreate(dns_task, "net_dns", 3072, NULL, 3, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
