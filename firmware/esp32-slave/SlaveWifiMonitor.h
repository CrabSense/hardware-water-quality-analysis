#pragma once
#include <WiFi.h>
#include <atomic>
#include <esp_timer.h>
#include "SlaveWifiRecovery.h"
#include "../shared/WifiOnboarding.h"

namespace wq {
static_assert(WQ_WIFI_PT100_DIAG && WQ_WIFI_TRANSPORT && WQ_WIFI_ONBOARDING &&
              !WQ_WIFI_MASTER && !WQ_ENABLE_OUTPUTS && !WQ_ENABLE_CAL_PULSE &&
              !WQ_FLOW_PHYSICAL && !WQ_ENABLE_RS485 && !WQ_ESPNOW_READONLY,
              "Slave Wi-Fi recovery requires the output-locked diagnostic build");

// Event callbacks run on the ESP32 network task. Only the main loop retries
// and writes frames, so diagnostics cannot interleave with a sensor line.
static std::atomic<uint32_t> lastDisconnect{0}, lostIpEvents{0};
inline void observeSlaveWifi() {
    WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
        if (event==ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            const auto reason=info.wifi_sta_disconnected.reason;
            // Don't replace the original failure with our own disconnect.
            if (reason!=WIFI_REASON_ASSOC_LEAVE) lastDisconnect.store(reason);
        } else if (event==ARDUINO_EVENT_WIFI_STA_LOST_IP) {
            ++lostIpEvents;
        }
    });
}

inline void maintainSlaveWifi(uint32_t now) {
    static SlaveWifiRecovery recovery;
    static uint32_t checked=0, reported=0;
    static bool sent=false;
    if (uint32_t(now-checked)<250 || !*WQ_WIFI_SSID) return;
    checked=now;
    const bool online=WiFi.status()==WL_CONNECTED && uint32_t(WiFi.localIP())!=0;
    if (recovery.due(now,online)) {
        // Fallback if the SDK's immediate reconnect did not restore an IPv4 lease.
        // Keep credentials, reapply the configured SSID even if initial begin failed.
        if (WiFi.getMode()!=WIFI_STA) WiFi.mode(WIFI_STA);
        WiFi.disconnect(false,false);
        const auto result=WiFi.begin(WQ_WIFI_SSID,WQ_WIFI_PASSWORD);
        Serial.printf("WB WIFI retry=%lu status=%d reason=%u\n",
            (unsigned long)recovery.attempts,int(result),unsigned(lastDisconnect.load()));
    }
    if (!online || benchConsole.availableForWrite()<512) { sent=false; return; }
    if (sent && uint32_t(now-reported)<5000) return;
    char line[112];
    if (formatSlaveWifi(line,ESP.getEfuseMac(),unsigned(esp_reset_reason()),
                        uint32_t(esp_timer_get_time()/1000000),WiFi.RSSI(),
                        lastDisconnect.load(),recovery.attempts,lostIpEvents.load())) {
        sent=benchConsole.print(line)>0;
        reported=now;
    }
}
}
