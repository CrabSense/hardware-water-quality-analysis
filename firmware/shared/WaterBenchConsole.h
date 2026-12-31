#pragma once

#include <Arduino.h>

#if defined(WQ_WIFI_TRANSPORT) && WQ_WIFI_TRANSPORT
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <freertos/stream_buffer.h>
#include <freertos/semphr.h>
#include "WifiRecoveryPolicy.h"
#include <atomic>
#include <time.h>
#include <esp_system.h>
#include "WaterBenchWifiConfig.h"

#ifndef WQ_WIFI_TRANSPORT_HOST
#define WQ_WIFI_TRANSPORT_HOST ""
#define WQ_WIFI_TRANSPORT_PORT 8096
#define WQ_WIFI_TRANSPORT_KEY ""
#endif

namespace wq {
// Commissioning only: reconnect transport, but latch command restrictions after loss.
// No physical outputs or RS485 are allowed by Hardware.h.
class WaterBenchNetworkConsole : public Print {
    StreamBufferHandle_t incoming=nullptr, outgoing=nullptr;
    std::atomic<bool> active{false}, failed{false}, inspection{false};
    std::atomic<uint32_t> generation{0};
    std::atomic<bool> overflow{false};
    // One optional, replaceable observation. Never enqueue telemetry in the
    // evidence/command buffer or wait for the network from the actuator loop.
    std::atomic<uint32_t> twinPending{0};
    SemaphoreHandle_t buffers=nullptr;
    void resetSession() {
        xSemaphoreTake(buffers,portMAX_DELAY);
        if(active.exchange(false)) inspection.store(true);
        ++generation; overflow.store(false);
        twinPending.store(0);
        xStreamBufferReset(incoming); xStreamBufferReset(outgoing);
        xSemaphoreGive(buffers);
    }
    char hello[85]{};

    static void task(void* self) { static_cast<WaterBenchNetworkConsole*>(self)->run(); }

    void run() {
        Serial.printf("WB BOOT reset=%d heap=%u\n",int(esp_reset_reason()),unsigned(ESP.getFreeHeap()));
        uint32_t lastDiagnostic=millis()-5000, lastNtpRetry=millis();
        while (!failed.load()) {
            if (WiFi.status()!=WL_CONNECTED || time(nullptr)<1704067200) {
                if (uint32_t(millis()-lastDiagnostic)>=5000) {
                    Serial.printf("WB WIFI wait status=%d ip=%s clock=%s\n",int(WiFi.status()),
                                  WiFi.localIP().toString().c_str(),time(nullptr)<1704067200?"waiting":"ready");
                    lastDiagnostic=millis();
                }
                if(WiFi.status()==WL_CONNECTED && uint32_t(millis()-lastNtpRetry)>=30000) {
                    lastNtpRetry=millis();
                    configTime(0,0,WQ_WIFI_NTP_SERVER);
                    Serial.println("WB WIFI NTP retry");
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
            resetSession();
            Serial.printf("WB WIFI session closed; inspection=%u generation=%lu uptime=%lu heap=%u RSSI=%d; retrying\n",unsigned(inspection.load()),(unsigned long)generation.load(),(unsigned long)millis(),unsigned(ESP.getFreeHeap()),WiFi.RSSI());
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
        while (client.connected() && !failed.load() && !overflow.load()) {
            for (unsigned budget=0;budget<512 && client.available();++budget) {
                const int byte=client.read();
                if (byte<0) return;
                if (byte=='\r') continue;
                if (byte=='\n') {
                    line[used]='\0';
                    if (!active.load()) {
                        if (strcmp(line,"WB READY")) return;
                        active.store(true);
                        Serial.printf("WB WIFI session ready; inspection=%u\n",unsigned(inspection.load()));
                        last=millis();
                    } else if (!strcmp(line,"WB PING")) {
                        pongPending=true;
                        last=millis();
                    } else {
                        if (!wifiCommandAllowedAfterLoss(inspection.load(),line, WQ_WIFI_MASTER==0)) {
                            Serial.println("WB WIFI command blocked pending inspection/reset");
                            used=0; last=millis(); continue;
                        }
                        line[used]='\n';
                        xSemaphoreTake(buffers,portMAX_DELAY);
                        const bool queued=xStreamBufferSpacesAvailable(incoming)>=used+1 &&
                            xStreamBufferSend(incoming,line,used+1,0)==used+1;
                        xSemaphoreGive(buffers);
                        if(!queued) return;
                        last=millis();
                    }
                    used=0;
                } else {
                    if (byte<32 || byte>126 || used==sizeof(line)-1) return;
                    line[used++]=char(byte);
                }
            }
            if (active.load()) {
                xSemaphoreTake(buffers,portMAX_DELAY);
                size_t count=xStreamBufferReceive(outgoing,chunk,sizeof(chunk),0);
                xSemaphoreGive(buffers);
                if (count) {
                    if (client.write(chunk,count)!=count) return;
                    outputAtBoundary=chunk[count-1]=='\n';
                }
                if (pongPending && outputAtBoundary) {
                    if (client.print("WB PONG\n")!=8) return;
                    pongPending=false;
                }
                if (!count && outputAtBoundary) {
                    const uint32_t sample=twinPending.exchange(0);
                    if (sample) {
                        #if WQ_ESPNOW_MASTER
                        char msg[]="TWIN 2 0 0 0 000\n";
                        const uint8_t mask=uint8_t(sample>>8);
                        msg[13]+=mask/100;msg[14]+=(mask/10)%10;msg[15]+=mask%10;
                        #else
                        char msg[]="TWIN 1 0 0 0\n";
                        #endif
                        msg[7]+=sample&15u;
                        msg[9]+=(sample>>4)&1u;
                        msg[11]+=(sample>>5)&3u;
                        if(client.write(reinterpret_cast<const uint8_t*>(msg),sizeof(msg)-1)!=sizeof(msg)-1) return;
                    }
                }
            }
            if (uint32_t(millis()-last)>(active.load()?5000u:45000u)) return;
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }

public:
    // Reports software gate state only. A line carries no command or ACK.
    void observeTwin(uint32_t now,uint8_t channel,bool linked,uint8_t vial,uint8_t relayMask=0) {
        const uint32_t sample=128u | (channel&15u) | (uint32_t(linked)<<4) | ((vial&3u)<<5) | (uint32_t(relayMask)<<8);
        static uint32_t last=0,at=0;
        if ((sample!=last || uint32_t(now-at)>=750u) && active.load()) {
            twinPending.store(sample);
            last=sample;at=now;
        }
    }
    void begin(unsigned long baud) {
#if defined(WQ_USB_BENCH)
        Serial.setTxBufferSize(4096);
#endif
        Serial.begin(baud);
    }
    void start() {
        if (!*WQ_WIFI_TRANSPORT_HOST || strlen(WQ_WIFI_TRANSPORT_KEY)!=64 || !*WQ_KIOSK_CA_PEM) return;
        buffers=xSemaphoreCreateMutex();
        incoming=xStreamBufferCreate(1024,1);
        outgoing=xStreamBufferCreate(8192,1);
        snprintf(hello,sizeof(hello),"WB1 %012llx %s\n",
                 (unsigned long long)(ESP.getEfuseMac()&0xffffffffffffULL),WQ_WIFI_TRANSPORT_KEY);
        if (!buffers || !incoming || !outgoing || xTaskCreate(task,"wb-console",8192,this,1,nullptr)!=pdPASS)
            failed.store(true);
    }

    // Local service input is isolated from the authenticated network line parser.
    const char* serviceLine() {
        static char line[128]; static size_t used=0; static bool overflowed=false;
        for(unsigned budget=0;budget<128 && Serial.available();++budget){
            int c=Serial.read();
            if(c=='\r'||c=='\n'){
                if(!overflowed && used){line[used]=0;used=0;return line;}
                used=0;overflowed=false;
            }else if(c>=32&&c<=126&&used<sizeof(line)-1&&!overflowed)line[used++]=char(c);
            else overflowed=true;
        }
        return nullptr;
    }
    bool serviceReply=false;
    bool lost() const { return failed.load(); }
    uint32_t sessionGeneration() const { return generation.load(); }
    int available() { return active.load() && !failed.load() ? xStreamBufferBytesAvailable(incoming) : 0; }
    int read() {
        if(!buffers) return -1;
        uint8_t byte;
        xSemaphoreTake(buffers,portMAX_DELAY);
        bool ok=active.load() && !failed.load() && xStreamBufferReceive(incoming,&byte,1,0)==1;
        xSemaphoreGive(buffers);
        return ok ? byte : -1;
    }
    int availableForWrite() override {
#if defined(WQ_USB_BENCH)
        return Serial.availableForWrite();
#else
        return active.load() && !failed.load() ? xStreamBufferSpacesAvailable(outgoing) : 0;
#endif
    }
    size_t write(uint8_t byte) override { return write(&byte,1); }
    size_t write(const uint8_t* data,size_t size) override {
        if (serviceReply || !active.load()) return Serial.write(data,size);
        if (failed.load()) return 0;
        xSemaphoreTake(buffers,portMAX_DELAY);
        const bool ok=active.load() && size<=xStreamBufferSpacesAvailable(outgoing) &&
            xStreamBufferSend(outgoing,data,size,0)==size;
        xSemaphoreGive(buffers);
        // Overflow ends this session; do not permanently disable diagnostics.
        if(!ok && active.load()) { inspection.store(true); overflow.store(true); }
        return ok ? size : 0;
    }
};
inline WaterBenchNetworkConsole& networkConsole() {
    static WaterBenchNetworkConsole console;
    return console;
}
static WaterBenchNetworkConsole& benchConsole=networkConsole();
inline void startBenchConsole() {
#if !defined(WQ_USB_BENCH)
    benchConsole.start();
#else
    static_assert(WQ_FLOW_PHYSICAL && WQ_ESPNOW_FLOW && WQ_ENABLE_OUTPUTS, "USB test requires the supervised physical build");
#endif
}
}
#else
namespace wq {
static HardwareSerial& benchConsole=Serial;
inline void startBenchConsole() {}
}
#endif
