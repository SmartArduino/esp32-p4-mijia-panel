#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Call once after nvs_flash_init. A successful start does not imply an IP.
bool net_start(void);
bool net_connected(void);
bool net_is_configured(void);
void net_status(char *buf, size_t len);

// Called by a UI callback with the LVGL lock held.
void net_wifi_open(void);

// Non-blocking operations used by the Wi-Fi overlay.
#define NET_MAX_APS 24
typedef struct {
    char ssid[33];
    int8_t rssi;
    uint8_t channel;
    bool secure;
} net_ap_t;

enum { NET_SCAN_PENDING = -1, NET_SCAN_FAILED = -2 };
bool net_scan_begin(void);
int net_scan_read(net_ap_t out[NET_MAX_APS]);
bool net_join(const net_ap_t *ap, const char *password);

#ifdef __cplusplus
}
#endif
