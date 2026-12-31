#pragma once
#include <Arduino.h>
#include "PortMap.h"
#include "Hardware.h"
namespace wq {
// Manifest declares firmware-known wiring, not detected loads or network provisioning.
// No credentials, no commands, no claims that a physical device is present.
inline bool emitInventory(String* out, const char* text) {
    if (!out) { benchConsole.print(text); return true; }
    if (out->length() + strlen(text) > 7000) return false;
    *out += text;
    return true;
}
inline bool portJson(String* out, bool& first, const char* id, const char* kind, const char* direction,
                     unsigned channel, int gpio, int gpio2, bool assigned) {
    char item[192];
    const int wrote = snprintf(item, sizeof(item),
        "%s{\"portId\":\"%s\",\"kind\":\"%s\",\"direction\":\"%s\",\"channel\":%u,\"gpio\":%s",
        first ? "" : ",", id, kind, direction, channel, gpio >= 0 ? "" : "null");
    if (wrote < 0 || wrote >= (int)sizeof(item)) return false;
    if (!emitInventory(out, item)) return false;
    if (gpio >= 0) {
        char pin[16];
        snprintf(pin, sizeof(pin), "%d", gpio);
        if (!emitInventory(out, pin)) return false;
    }
    if (gpio2 >= 0) {
        char second[24];
        snprintf(second, sizeof(second), ",\"gpio2\":%d", gpio2);
        if (!emitInventory(out, second)) return false;
    }
    char tail[96];
    snprintf(tail, sizeof(tail), ",\"assigned\":%s,\"discovery\":\"declared\",\"remoteControl\":false}", assigned ? "true" : "false");
    if (!emitInventory(out, tail)) return false;
    first = false;
    return true;
}
inline bool inventoryJson(String& out, bool master, bool cameraSupported) {
    out = "";
    if (WQ_FLOW_SIMULATED) return false;
    char head[320];
    const int wrote = snprintf(head, sizeof(head),
        "{\"schemaVersion\":1,\"revision\":%u,\"board\":\"%s\",\"role\":\"%s\",\"hardwareId\":\"%012llx\",\"outputsEnabled\":%s,\"rs485Enabled\":%s,\"espNowFlowEnabled\":%s,\"cameraSupported\":%s,\"ports\":[",
        master ? 3u : 2u,
        master ? "EITEK-WERS3-8IO-4AI" : "ESP32-S3-N16R8", master ? "master" : "slave",
        (unsigned long long)(ESP.getEfuseMac() & 0xffffffffffffULL),
        WQ_ENABLE_OUTPUTS ? "true" : "false", WQ_ENABLE_RS485 ? "true" : "false", WQ_FLOW_PHYSICAL && WQ_ESPNOW_FLOW ? "true" : "false", cameraSupported ? "true" : "false");
    if (wrote < 0 || wrote >= (int)sizeof(head) || !emitInventory(&out, head)) return false;
    bool first = true;
    if (master) {
        for (unsigned i = 0; i < 8; ++i) {
            const unsigned ch=i+1;
            const char* kind=ch==SAMPLE_RELAY||ch==RINSE_RELAY?"relay_pump":ch==8?"relay_light":ch==1?"relay":"relay_valve";
            if (!portJson(&out, first, RELAY_IDS[i], kind, "output", ch, EITEK_RELAYS[i], -1, relayAssigned(ch))) return false;
        }
        for (unsigned i = 0; i < 8; ++i) {
            char id[8];
            snprintf(id, sizeof(id), "di-%u", i + 1);
            if (!portJson(&out, first, id, "digital_input", "input", i + 1, EITEK_INPUTS[i], -1, false)) return false;
        }
        for (unsigned i = 0; i < 2; ++i)
            if (!portJson(&out, first, ADC_IDS[i], "ads1115", "input", i + 3, -1, -1, false)) return false;
        if (!portJson(&out, first, "rs485", "uart", "bidirectional", 1, 17, 18, true)) return false;
    } else {
        for (unsigned i = 0; i < 8; ++i)
            if (!portJson(&out, first, DOSING_IDS[i], "mosfet_pump", "output", i + 1, SLAVE_PUMPS[i], -1, pumpAssigned(i+1))) return false;
        if (!portJson(&out, first, "pt100", "max31865_spi", "input", 1, 10, -1, true)) return false;
        if (!portJson(&out, first, "ph", "esp32_adc", "input", 1, SLAVE_PH_ADC, -1, true)) return false;
        if (!portJson(&out, first, "tds", "esp32_adc", "input", 2, SLAVE_TDS_ADC, -1, true)) return false;
        if (!portJson(&out, first, "rs485", "uart", "bidirectional", 1, 8, 9, true)) return false;
        if (!portJson(&out, first, "camera", "usb_uvc", "input", 1, 19, 20, cameraSupported)) return false;
    }
    return emitInventory(&out, "]}");
}
inline void inventory(bool master, bool cameraSupported) {
    if (WQ_FLOW_SIMULATED) { benchConsole.println("FLOW SIM INVENTORY withheld; do not attach production gateway"); return; }
    String json;
    if (!inventoryJson(json, master, cameraSupported)) { benchConsole.println("INVENTORY withheld"); return; }
    benchConsole.print("INVENTORY ");
    benchConsole.println(json);
}
}
