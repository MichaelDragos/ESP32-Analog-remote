#pragma once

// =============================================================================
// Wi-Fi Credentials Template
// =============================================================================
// 1. Copy this file to: shutter_remote/secrets.h
// 2. Replace the placeholders with your 2.4 GHz Wi-Fi network name & password.
//    (ESP32-S3 supports 2.4 GHz Wi-Fi only — 5 GHz networks will not connect.)
// 3. secrets.h is listed in .gitignore so your credentials won't be committed.
// =============================================================================

static const char* WIFI_SSID     = "YOUR_2.4GHZ_WIFI_SSID";
static const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
