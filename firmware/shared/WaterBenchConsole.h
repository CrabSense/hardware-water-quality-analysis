#pragma once

#include <Arduino.h>

#if defined(WQ_WIFI_TRANSPORT) && WQ_WIFI_TRANSPORT
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <freertos/stream_buffer.h>
#include <atomic>
#include <time.h>
#include "WaterBenchWifiConfig.h"

#ifndef WQ_WIFI_TRANSPORT_HOST
#define WQ_WIFI_TRANSPORT_HOST ""
#define WQ_WIFI_TRANSPORT_PORT 8096
#define WQ_WIFI_TRANSPORT_KEY ""
#endif

namespace wq {
// Network I/O runs outside the controller loop. A lost active session is
// latched until reset, so buffered bytes cannot become commands in a new session.
class WaterBenchNetworkConsole : public Print {
    StreamBufferHandle_t incoming=nullptr, outgoing=nullptr;
    std::atomic<bool> active{false}, failed{false};
    char hello[85]{};

    static void task(void* self) { static_cast<WaterBenchNetworkConsole*>(self)->run(); }

    void run() {
        uint32_t lastDiagnostic=millis()-5000;
        while (!failed.load()) {
            if (WiFi.status()!=WL_CONNECTED || time(nullptr)<1704067200) {
                if (uint32_t(millis()-lastDiagnostic)>=5000) {
                    Serial.printf("WB WIFI wait status=%d ip=%s clock=%s\n",int(WiFi.status()),
                                  WiFi.localIP().toString().c_str(),time(nullptr)<1704067200?"waiting":"ready");
                    lastDiagnostic=millis();
                }
                vTaskDelay(pdMS_TO_TICKS(250));
                continue;
            }
            WiFiClientSecure client;
            client.setCACert(WQ_KIOSK_CA_PEM);
            client.setTimeout(1000);
            client.setHandshakeTimeout(4);
            if (client.connect(WQ_WIFI_TRANSPORT_HOST,WQ_WIFI_TRANSPORT_PORT,3000)) {
                Serial.println("WB WIFI TLS connected; waiting for Kiosk");
                if (client.print(hello)==strlen(hello)) exchange(client);
            } else {
                char detail[128]{};
                const int result=client.lastError(detail,sizeof(detail));
                Serial.printf("WB WIFI connection failed ip=%s code=%d detail=%s\n",
                              WiFi.localIP().toString().c_str(),result,detail);
            }
            client.stop();
            if (active.exchange(false)) failed.store(true);
            if (!failed.load()) vTaskDelay(pdMS_TO_TICKS(2000));
        }
        vTaskDelete(nullptr);
    }

    void exchange(WiFiClientSecure& client) {
        char line[192];
        size_t used=0;
        bool pongPending=false, outputAtBoundary=true;
        uint32_t last=millis();
        uint8_t chunk[1024];
        while (client.connected() && !failed.load()) {
            for (unsigned budget=0;budget<512 && client.available();++budget) {
                const int byte=client.read();
                if (byte<0) return;
                if (byte=='\r') continue;
                if (byte=='\n') {
                    line[used]='\0';
                    if (!active.load()) {
                        if (strcmp(line,"WB READY")) return;
                        active.store(true);
                        last=millis();
                    } else if (!strcmp(line,"WB PING")) {
                        pongPending=true;
                        last=millis();
                    } else {
                        line[used]='\n';
                        if (xStreamBufferSpacesAvailable(incoming)<used+1 ||
                            xStreamBufferSend(incoming,line,used+1,0)!=used+1) return;
                        last=millis();
                    }
                    used=0;
                } else {
                    if (byte<32 || byte>126 || used==sizeof(line)-1) return;
                    line[used++]=char(byte);
                }
            }
            if (active.load()) {
                size_t count=xStreamBufferReceive(outgoing,chunk,sizeof(chunk),0);
                if (count) {
                    if (client.write(chunk,count)!=count) return;
                    outputAtBoundary=chunk[count-1]=='\n';
                }
                if (pongPending && outputAtBoundary) {
                    if (client.print("WB PONG\n")!=8) return;
                    pongPending=false;
                }
            }
            if (uint32_t(millis()-last)>(active.load()?5000u:45000u)) return;
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }

public:
    void begin(unsigned long baud) { Serial.begin(baud); }
    void start() {
        if (!*WQ_WIFI_TRANSPORT_HOST || strlen(WQ_WIFI_TRANSPORT_KEY)!=64 || !*WQ_KIOSK_CA_PEM) return;
        incoming=xStreamBufferCreate(1024,1);
        outgoing=xStreamBufferCreate(8192,1);
        snprintf(hello,sizeof(hello),"WB1 %012llx %s\n",
                 (unsigned long long)(ESP.getEfuseMac()&0xffffffffffffULL),WQ_WIFI_TRANSPORT_KEY);
        if (!incoming || !outgoing || xTaskCreate(task,"wb-console",8192,this,1,nullptr)!=pdPASS)
            failed.store(true);
    }

    bool lost() const { return failed.load(); }
    int available() { return active.load() && !failed.load() ? xStreamBufferBytesAvailable(incoming) : 0; }
    int read() {
        uint8_t byte;
        return available() && xStreamBufferReceive(incoming,&byte,1,0)==1 ? byte : -1;
    }
    int availableForWrite() override {
        return active.load() && !failed.load() ? xStreamBufferSpacesAvailable(outgoing) : 0;
    }
    size_t write(uint8_t byte) override { return write(&byte,1); }
    size_t write(const uint8_t* data,size_t size) override {
        if (!active.load()) return Serial.write(data,size);
        if (failed.load()) return 0;
        if (size<=xStreamBufferSpacesAvailable(outgoing) &&
            xStreamBufferSend(outgoing,data,size,0)==size) return size;
        failed.store(true);
        return 0;
    }
};
inline WaterBenchNetworkConsole& networkConsole() {
    static WaterBenchNetworkConsole console;
    return console;
}
static WaterBenchNetworkConsole& benchConsole=networkConsole();
inline void startBenchConsole() { benchConsole.start(); }
}
#else
namespace wq {
static HardwareSerial& benchConsole=Serial;
inline void startBenchConsole() {}
}
#endif
