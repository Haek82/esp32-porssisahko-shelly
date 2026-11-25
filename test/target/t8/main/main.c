/* T8 compile check: calls every net_* function. Never flashed. */
#include <stdio.h>
#include "net.h"

void app_main(void)
{
    char ssid[33], pass[12], ip[16];
    net_ap_info_t aps[16];
    int n = 0;
    static char resp[2048];
    net_http_result_t r;

    net_init();
    net_sta_start("x", "y");
    net_state();
    net_ip(ip, sizeof ip);
    net_rssi();
    net_offline_ms();
    net_ap_start(ssid, sizeof ssid, pass, sizeof pass);
    net_sta_try("x", "y", 15000);
    net_sta_try_end();
    net_scan(aps, 16, &n);
    net_time_valid();
    net_https("GET", "https://example.com/", NULL, NULL, resp, sizeof resp, &r, 10000);
    net_https("POST", "https://example.com/x", "application/json", "{}", resp, sizeof resp, &r, 10000);
    printf("%d %d\n", n, r.status);
}
