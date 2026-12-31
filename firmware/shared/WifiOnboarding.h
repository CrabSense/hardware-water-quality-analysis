#pragma once

#include "Hardware.h"
#include "Inventory.h"

#if defined(WQ_WIFI_ONBOARDING) && WQ_WIFI_ONBOARDING && !defined(WQ_USB_BENCH)
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <time.h>
#include "WaterBenchWifiConfig.h"

static_assert(!WQ_ENABLE_RS485 && ((!WQ_ENABLE_OUTPUTS && !WQ_ESPNOW_FLOW) || (WQ_FLOW_PHYSICAL && WQ_FLOW_HARDWARE_CONFIRMED)),
              "Wi-Fi onboarding must not enable actuation or the controller bus");

namespace wq {
class RegistrationReply : public Stream {
public:
    String body;
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    size_t write(uint8_t byte) override { return write(&byte, 1); }
    size_t write(const uint8_t* data, size_t size) override {
        if (size > 1024 - body.length()) return 0;
        return body.concat(reinterpret_cast<const char*>(data), size) ? size : 0;
    }
};

inline bool registerWifiController(const char* code, Preferences& settings) {
    WiFiClientSecure client;
    client.setCACert(WQ_KIOSK_CA_PEM);
    HTTPClient http;
    http.setConnectTimeout(4000);
    http.setTimeout(4000);
    const String endpoint = String(WQ_KIOSK_HTTPS_URL) + "/api/controllers/register";
    if (!http.begin(client, endpoint)) return false;
    http.addHeader("Content-Type", "application/json");
    JsonDocument request;
    request["deviceCode"] = code;
    request["mac"] = WiFi.macAddress();
    request["firmware"] = "waterbench-wifi-onboarding";
    request["ipAddress"] = WiFi.localIP().toString();
    String body;
    serializeJson(request, body);
    const int result = http.POST(body);
    if (result != HTTP_CODE_CREATED || http.getSize() > 1024) {
        http.end();
        Serial.printf("WATERBENCH WIFI registration HTTP=%d\n", result);
        return false;
    }
    RegistrationReply response;
    const int length = http.writeToStream(&response);
    http.end();
    if (length <= 0) return false;
    JsonDocument reply;
    const auto error = deserializeJson(reply, response.body);
    if (error || !reply["ok"].as<bool>() || reply["controller_id"].as<String>() != code) return false;
    const String state = reply["status"].as<String>();
    if (state == "Pending" || state == "Rejected" || state == "Revoked" || state == "Maintenance") {
        Serial.printf("WATERBENCH WIFI %s\n", state.c_str());
        return false;
    }
    if (state != "Approved" && state != "Online") return false;
    const String secret = reply["secret"].as<String>();
    // A JSON null becomes the four letters "null" and must not be stored as a credential.
    if (secret.length() < 32 || secret.length() > 256 || secret == "null" ||
        settings.putString("edgeSecret", secret) != secret.length()) {
        Serial.println("WATERBENCH WIFI approval has no saved credential");
        return false;
    }
    Serial.println("WATERBENCH WIFI approved; credential saved");
    return true;
}

inline int publishWaterInventory(const String& secret, bool master) {
    if (secret.isEmpty() || secret.length() > 256) return 0;
    String json;
    if (!inventoryJson(json, master, !master)) return 0;
    WiFiClientSecure client;
    client.setCACert(WQ_KIOSK_CA_PEM);
    HTTPClient http;
    http.setConnectTimeout(4000);
    http.setTimeout(4000);
    const String endpoint = String(WQ_KIOSK_HTTPS_URL) + "/api/controllers/inventory";
    if (!http.begin(client, endpoint)) return 0;
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-Device-Key", secret);
    const int result = http.POST(json);
    http.end();
    Serial.printf("WATERBENCH WIFI inventory HTTP=%d\n", result);
    return result;
}

inline void wifiOnboardingTask(void* argument) {
    const bool master = argument != nullptr;
    Preferences settings;
    if (!settings.begin("wb-onboard")) {
        Serial.println("WATERBENCH WIFI credential storage unavailable");
        vTaskDelete(nullptr);
        return;
    }
    char code[40];
    snprintf(code, sizeof(code), "waterbench-%s-%012llx", master ? "master" : "slave",
             (unsigned long long)(ESP.getEfuseMac() & 0xffffffffffffULL));
    for (;;) {
        if (WiFi.status() == WL_CONNECTED && time(nullptr) >= 1704067200) {
            const String saved = settings.getString("edgeSecret", "");
            if ((saved.length() < 32 || saved == "null") && !registerWifiController(code, settings)) {
                vTaskDelay(pdMS_TO_TICKS(15000));
                continue;
            }
            const int published = publishWaterInventory(settings.getString("edgeSecret", ""), master);
            // 409 can mean the save failed concurrency; only 200 means ports were stored.
            if (published == HTTP_CODE_OK) break;
        }
        vTaskDelay(pdMS_TO_TICKS(15000));
    }
    settings.end();
    vTaskDelete(nullptr);
}

inline void startWifiOnboarding(bool master) {
    if (!*WQ_WIFI_SSID) return;
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(WQ_WIFI_SSID, WQ_WIFI_PASSWORD);
    configTime(0, 0, WQ_WIFI_NTP_SERVER);
    const String url(WQ_KIOSK_HTTPS_URL);
    if (!url.startsWith("https://") || url.endsWith("/") || !*WQ_KIOSK_CA_PEM) {
        return;
    }
    static bool masterRole = true;
    if (xTaskCreate(wifiOnboardingTask, "wb-onboard", 12288, master ? &masterRole : nullptr, 1, nullptr) != pdPASS)
        Serial.println("WATERBENCH WIFI could not start registration task");
}
}
#else
namespace wq {
inline void startWifiOnboarding(bool) {}
}
#endif
