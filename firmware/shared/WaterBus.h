#pragma once
#include "Hardware.h"
#ifndef WQ_ESPNOW_READONLY
#define WQ_ESPNOW_READONLY 0
#endif
#ifndef WQ_ESPNOW_MASTER
#define WQ_ESPNOW_MASTER 0
#endif
#ifndef WQ_ESPNOW_PEER_MAC
#define WQ_ESPNOW_PEER_MAC 0ULL
#endif
#define WQ_LINK_ENABLED (WQ_ENABLE_RS485 || WQ_ESPNOW_READONLY)

#if WQ_ESPNOW_READONLY
static_assert(!WQ_ENABLE_OUTPUTS && !WQ_ENABLE_RS485, "Read-only radio: outputs and RS485 must be disabled");
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "EspNowFrame.h"

namespace wq {
// Fixed peer, unencrypted read-only commissioning. No remote writes accepted.
// Callback only copies validated frames to a bounded queue.
class WaterBus {
    static constexpr uint8_t channel=6;
    uint8_t peer[6]{};
    QueueHandle_t inbox=nullptr;
    bool ready=false, pending=false;
    uint32_t session=0, sequence=0;
    static WaterBus*& instance(){static WaterBus* p=nullptr;return p;}
    static void onRx(const uint8_t* mac,const uint8_t* bytes,int n){
        WaterBus* self=instance();
        if(!self||!self->inbox||!mac||!bytes||n!=int(sizeof(RadioFrame))||memcmp(mac,self->peer,6))return;
        RadioFrame f{};
        memcpy(&f,bytes,sizeof(f));
        if(radioValid(f,WQ_ESPNOW_MASTER?RADIO_RESPONSE:RADIO_REQUEST))xQueueSend(self->inbox,&f,0);
    }
    bool check(const char* label,esp_err_t rc){
        if(rc==ESP_OK)return true;
        Serial.printf("ESPNOW ERROR %s %s\n",label,esp_err_to_name(rc));return false;
    }
    bool sendFrame(const uint8_t* data,size_t n,uint8_t kind){
        RadioFrame f{};f.magic=RADIO_MAGIC;f.session=session;f.sequence=sequence;
        f.kind=kind;f.length=uint8_t(n);memcpy(f.data,data,n);
        return check("send",esp_now_send(peer,reinterpret_cast<const uint8_t*>(&f),sizeof(f)));
    }
public:
    explicit WaterBus(HardwareSerial&){}
    void begin(int,int){
        constexpr uint64_t mac=WQ_ESPNOW_PEER_MAC;
        if(!mac||mac>0xffffffffffffULL||((mac>>40)&1)){Serial.println("ESPNOW ERROR configure unicast WQ_ESPNOW_PEER_MAC");return;}
        for(unsigned i=0;i<6;++i)peer[i]=uint8_t(mac>>((5-i)*8));
        if(!WiFi.mode(WIFI_STA)){Serial.println("ESPNOW ERROR WIFI_STA");return;}
        WiFi.disconnect(false,false);
        if(!check("power_save",esp_wifi_set_ps(WIFI_PS_NONE))||!check("channel",esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE)))return;
        inbox=xQueueCreate(8,sizeof(RadioFrame));
        if(!inbox){Serial.println("ESPNOW ERROR queue");return;}
        if(!check("init",esp_now_init()))return;
        esp_now_peer_info_t info{};memcpy(info.peer_addr,peer,6);info.channel=channel;info.ifidx=WIFI_IF_STA;
        info.encrypt=false;
        if(!check("peer",esp_now_add_peer(&info)))return;
        instance()=this;
        if(!check("callback",esp_now_register_recv_cb(onRx))){instance()=nullptr;return;}
        do{session=esp_random();}while(!session);
        ready=true;
        Serial.printf("ESPNOW READY READ_ONLY role=%s channel=%u peer=%012llX\n",WQ_ESPNOW_MASTER?"MASTER":"SLAVE",unsigned(channel),(unsigned long long)mac);
    }
    void discard(){pending=false;if(inbox){RadioFrame f{};while(xQueueReceive(inbox,&f,0)==pdTRUE){}}}
    void send(const uint8_t* data,size_t n){
        if(!ready)return;
        if(WQ_ESPNOW_MASTER){
            if(!radioRequest(data,n)){Serial.println("ESPNOW REJECT write");return;}
            if(++sequence==0)++sequence;
            pending=sendFrame(data,n,RADIO_REQUEST);
        }else if(pending&&radioResponse(data,n)){
            pending=false;sendFrame(data,n,RADIO_RESPONSE);
        }
    }
    size_t receive(uint8_t* out){
        if(!ready)return 0;
        RadioFrame f{};
        for(unsigned budget=0;budget<8&&xQueueReceive(inbox,&f,0)==pdTRUE;++budget){
            if(WQ_ESPNOW_MASTER){
                if(!pending||!radioMatches(f,session,sequence))continue;
                pending=false;
            }else{
                if(!radioValid(f,RADIO_REQUEST))continue;
                session=f.session;sequence=f.sequence;pending=true;
            }
            memcpy(out,f.data,f.length);return f.length;
        }
        return 0;
    }
};
}
#else
namespace wq { using WaterBus=Bus; }
#endif
