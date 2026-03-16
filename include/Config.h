#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

// ============================================================
// WiFi Access Point Configuration
// ============================================================
#define WIFI_SSID          "GNSS_GW"
#define WIFI_PASSWORD      "gnss1234"
#define WIFI_CHANNEL       6
#define WIFI_MAX_CONNECTIONS 4
#define AP_IP_ADDR         IPAddress(192, 168, 4, 1)
#define AP_GATEWAY         IPAddress(192, 168, 4, 1)
#define AP_SUBNET          IPAddress(255, 255, 255, 0)

// ============================================================
// NTRIP Caster Configuration
// ============================================================
#define NTRIP_PORT         2101
#define NTRIP_MOUNT_POINT  "RTCM"
#define NTRIP_MAX_CLIENTS  4

// ============================================================
// Bluetooth Configuration
// ============================================================
#define BT_DEVICE_NAME     "GNSS_Gateway"

// ============================================================
// Display Configuration
// ============================================================
#define DISPLAY_ROTATION   1       // Horizontal orientation
#define DISPLAY_UPDATE_MS  500

// ============================================================
// Buffer Sizes
// ============================================================
#define RTCM_BUFFER_SIZE   2048
#define BT_RX_BUFFER_SIZE  4096

// ============================================================
// Timing
// ============================================================
#define RECONNECT_INTERVAL_MS  5000
#define DISCOVERY_DURATION_MS  15000
#define BUTTON_DEBOUNCE_MS     200

#endif // CONFIG_H
