# TARGET ONLY (no host_sources.cmake): Wi-Fi STA/AP, captive DNS, scan, SNTP, HTTPS (T8).
idf_component_register(
    SRCS "src/net.c" "src/net_dns.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES esp_wifi esp_netif esp_event esp_http_client esp-tls mbedtls lwip esp_timer freertos log heap
                  esp_hw_support
)
