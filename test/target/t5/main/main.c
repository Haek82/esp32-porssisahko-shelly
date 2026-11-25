#include <stdio.h>
#include "sh_cloud.h"

void app_main(void)
{
    const char *ids[] = { "e4b063f1a2b3", "e4b063f1a2b3" };
    uint8_t ch[] = { 0, 1 };
    sh_status_t st[2];
    char err[64];
    int http = 0;
    esp_err_t e = sh_cloud_get("shelly-310-eu.shelly.cloud", "KEY", ids, ch, 2, st, &http, err, sizeof(err));
    printf("get %d %d %s\n", (int)e, http, err);
    e = sh_cloud_set("shelly-310-eu.shelly.cloud", "KEY", ids[0], 0, true, &http, err, sizeof(err));
    printf("set %d %d %s\n", (int)e, http, err);
}
