#pragma once

#if __has_include("WaterBenchWifi.local.h")
#include "WaterBenchWifi.local.h"
#else
#define WQ_WIFI_SSID ""
#define WQ_WIFI_PASSWORD ""
#define WQ_KIOSK_HTTPS_URL ""
#define WQ_KIOSK_CA_PEM ""
#endif
#ifndef WQ_WIFI_NTP_SERVER
#define WQ_WIFI_NTP_SERVER "pool.ntp.org"
#endif
