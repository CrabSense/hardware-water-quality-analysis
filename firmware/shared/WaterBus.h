#pragma once
#include "Hardware.h"
#ifndef WQ_ESPNOW_READONLY
#define WQ_ESPNOW_READONLY 0
#endif
#ifndef WQ_ESPNOW_MASTER
#define WQ_ESPNOW_MASTER 0
#endif
#ifndef WQ_ESPNOW_DRYRUN
#define WQ_ESPNOW_DRYRUN 0
#endif
static_assert(!WQ_ESPNOW_DRYRUN||WQ_ESPNOW_READONLY,"Dry run requires secure read-only radio base");
static_assert(!WQ_ESPNOW_FLOW||(WQ_ESPNOW_READONLY&&!WQ_ESPNOW_DRYRUN),"Flow mode must be separate from P4 dryrun");
#define WQ_LINK_ENABLED (WQ_ENABLE_RS485 || WQ_ESPNOW_READONLY)
#define WQ_COMMAND_LINK (WQ_ENABLE_RS485 || WQ_ESPNOW_FLOW)

#if WQ_ESPNOW_READONLY
static_assert(!WQ_ENABLE_RS485&&(!WQ_ENABLE_OUTPUTS||WQ_FLOW_PHYSICAL), "Radio modes forbid RS485 and unapproved physical outputs");
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <mbedtls/md.h>
#include "EspNowSecureFrame.h"
#if __has_include("EspNowKeys.local.h")
#include "EspNowKeys.local.h"
#else
// CI builds compile the full path but never provision a usable radio peer.
namespace wqkeys {
constexpr uint64_t MASTER_MAC=0, SLAVE_MAC=0;
constexpr uint8_t PMK[16]={}, LMK[16]={}, AUTH[32]={};
}
#endif

namespace wq {
class WaterBus {
    static constexpr uint8_t channel=6;
    uint8_t peer[6]{}, masterSession[16]{}, pollData[15]{};
    uint8_t pollLength=0;
    QueueHandle_t inbox=nullptr;
    bool ready=false;
    enum Phase { Idle, AwaitChallenge, AwaitReply, ReplyDue };
    Phase phase=Idle;
    SecureFrame current{};
    ChallengeGate gate;
    uint32_t sequence=0, started=0, sent=0, passed=0, failed=0, rejected=0;
    static WaterBus*& instance(){static WaterBus* p=nullptr;return p;}
    static void onRx(const uint8_t* mac,const uint8_t* bytes,int n){
        WaterBus* self=instance();
        if(!self||!self->inbox||!mac||!bytes||n!=int(sizeof(SecureFrame))||memcmp(mac,self->peer,6))return;
        SecureFrame f{};memcpy(&f,bytes,sizeof(f));
        // No HMAC, logging or blocking in the Wi-Fi callback.
        if(secureShape(f,WQ_ESPNOW_DRYRUN,WQ_ESPNOW_FLOW,WQ_FLOW_PHYSICAL))xQueueSend(self->inbox,&f,0);
    }
    bool check(const char* label,esp_err_t rc){
        if(rc==ESP_OK)return true;
        benchConsole.printf("ESPNOW ERROR %s %s\n",label,esp_err_to_name(rc));return false;
    }
    static bool macValid(uint64_t mac){return mac&&mac<=0xffffffffffffULL&&!((mac>>40)&1);}
    static void randomNonce(uint8_t* p){do{esp_fill_random(p,16);}while(!nonzero(p,16));}
    static bool auth(const SecureFrame& f,uint8_t* tag){
        const mbedtls_md_info_t* md=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
        return md&&mbedtls_md_hmac(md,wqkeys::AUTH,sizeof(wqkeys::AUTH),
            reinterpret_cast<const uint8_t*>(&f),offsetof(SecureFrame,tag),tag)==0;
    }
    static bool authentic(const SecureFrame& f){
        uint8_t tag[32]{};
        return auth(f,tag)&&constantEqual(tag,f.tag,32);
    }
    bool transmit(SecureFrame& f){
        if(!secureShape(f,WQ_ESPNOW_DRYRUN,WQ_ESPNOW_FLOW,WQ_FLOW_PHYSICAL)||!auth(f,f.tag))return false;
        return check("send",esp_now_send(peer,reinterpret_cast<const uint8_t*>(&f),sizeof(f)));
    }
    void stats(){
        if(sent&&sent%20==0)benchConsole.printf("ESPNOW STATS sent=%lu pass=%lu fail=%lu rejected=%lu\n",
            (unsigned long)sent,(unsigned long)passed,(unsigned long)failed,(unsigned long)rejected);
    }
    void fail(){phase=Idle;++failed;stats();}
public:
    explicit WaterBus(HardwareSerial&){}
    void begin(int,int){
        static_assert(sizeof(wqkeys::PMK)==16&&sizeof(wqkeys::LMK)==16&&sizeof(wqkeys::AUTH)==32,"key lengths");
        const uint64_t local=WQ_ESPNOW_MASTER?wqkeys::MASTER_MAC:wqkeys::SLAVE_MAC;
        const uint64_t remote=WQ_ESPNOW_MASTER?wqkeys::SLAVE_MAC:wqkeys::MASTER_MAC;
        if(!macValid(local)||!macValid(remote)||local==remote||!nonzero(wqkeys::PMK,16)||
           !nonzero(wqkeys::LMK,16)||!nonzero(wqkeys::AUTH,32)||constantEqual(wqkeys::PMK,wqkeys::LMK,16)){
            benchConsole.println("ESPNOW ERROR local key provisioning required");return;
        }
        for(unsigned i=0;i<6;++i)peer[i]=uint8_t(remote>>((5-i)*8));
        if(!WiFi.mode(WIFI_STA)){benchConsole.println("ESPNOW ERROR WIFI_STA");return;}
#if !defined(WQ_PRODUCTION_CANDIDATE) || defined(WQ_USB_BENCH)
        WiFi.disconnect(false,false);
#endif
        uint8_t own[6]{};
        if(!check("local_mac",esp_wifi_get_mac(WIFI_IF_STA,own)))return;
        uint64_t actual=0;for(uint8_t b:own)actual=(actual<<8)|b;
        if(actual!=local){benchConsole.println("ESPNOW ERROR wrong board or role");return;}
        if(!check("power_save",esp_wifi_set_ps(WIFI_PS_NONE)))return;
#if !defined(WQ_PRODUCTION_CANDIDATE) || defined(WQ_USB_BENCH)
        if(!check("channel",esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE)))return;
#endif
        inbox=xQueueCreate(8,sizeof(SecureFrame));
        if(!inbox){benchConsole.println("ESPNOW ERROR queue");return;}
        if(!check("init",esp_now_init())||!check("pmk",esp_now_set_pmk(wqkeys::PMK)))return;
        esp_now_peer_info_t info{};memcpy(info.peer_addr,peer,6);info.channel=
#if defined(WQ_PRODUCTION_CANDIDATE) && !defined(WQ_USB_BENCH)
        0;
#else
        channel;
#endif
        info.ifidx=WIFI_IF_STA;
        memcpy(info.lmk,wqkeys::LMK,16);info.encrypt=true;
        if(!check("peer",esp_now_add_peer(&info)))return;
        instance()=this;
        if(!check("callback",esp_now_register_recv_cb(onRx))){instance()=nullptr;return;}
        randomNonce(masterSession);
        ready=true;
        if(WQ_ESPNOW_FLOW)benchConsole.println(WQ_FLOW_PHYSICAL?"ESPNOW FLOW PHYSICAL SUPERVISED":"ESPNOW FLOW SIMULATION ONLY; no GPIO; no gateway");
        if(WQ_ESPNOW_DRYRUN)benchConsole.println("ESPNOW DRY_RUN: simulated commands only; outputs disabled");
        benchConsole.printf("ESPNOW READY SECURE READ_ONLY role=%s channel=%u peer=%012llX\n",WQ_ESPNOW_MASTER?"MASTER":"SLAVE",unsigned(channel),(unsigned long long)remote);
    }
    const uint8_t* peerSession()const{return current.session;}
    void invalidateSession(){if(phase!=Idle)fail();randomNonce(masterSession);sequence=0;}
    void discard(){
        if(WQ_ESPNOW_MASTER&&phase!=Idle)fail();
        phase=Idle;
        if(inbox){SecureFrame f{};for(unsigned i=0;i<8&&xQueueReceive(inbox,&f,0)==pdTRUE;++i){}}
    }
    void send(const uint8_t* data,size_t n){
        if(!ready)return;
        if(WQ_ESPNOW_MASTER){
            if(!secureReadRequest(data,n)&&!(WQ_ESPNOW_DRYRUN&&dryRequest(data,n))&&!(WQ_ESPNOW_FLOW&&flowRequest(data,n))){benchConsole.println("ESPNOW REJECT write");return;}
            if(phase!=Idle)fail();
            if(++sequence==0){randomNonce(masterSession);++sequence;}
            ++sent;started=millis();pollLength=uint8_t(n);memcpy(pollData,data,n);
            current=SecureFrame{};current.magic=modeMagic(WQ_ESPNOW_FLOW,WQ_FLOW_PHYSICAL);current.sequence=sequence;
            memcpy(current.session,masterSession,16);current.kind=HELLO;
            phase=AwaitChallenge;
            if(!transmit(current))fail();
        }else if(phase==ReplyDue&&((current.kind==READ_REQUEST&&secureReadResponse(data,n))||
                   ((WQ_ESPNOW_DRYRUN||WQ_ESPNOW_FLOW)&&current.kind==DRY_REQUEST&&dryResponse(data,n)))){
            phase=Idle;
            current.kind=current.kind==DRY_REQUEST?DRY_RESPONSE:READ_RESPONSE;current.length=uint8_t(n);
            memset(current.data,0,64);memcpy(current.data,data,n);
            transmit(current);
        }
    }
    size_t receive(uint8_t* out){
        if(!ready)return 0;
        SecureFrame f{};
        for(unsigned budget=0;budget<8&&xQueueReceive(inbox,&f,0)==pdTRUE;++budget){
            if(!authentic(f)){++rejected;continue;}
            if(WQ_ESPNOW_MASTER){
                if(phase==Idle||elapsed(millis(),started,CHALLENGE_MS)||!sameTransaction(current,f)){++rejected;continue;}
                if(phase==AwaitChallenge&&f.kind==CHALLENGE){
                    current=f;current.kind=pollLength==15?DRY_REQUEST:READ_REQUEST;current.length=pollLength;
                    memcpy(current.data,pollData,pollLength);phase=AwaitReply;
                    if(!transmit(current))fail();
                }else if(phase==AwaitReply&&f.kind==(current.kind==DRY_REQUEST?DRY_RESPONSE:READ_RESPONSE)&&sameChallenge(current,f)){
                    phase=Idle;++passed;stats();memcpy(out,f.data,f.length);return f.length;
                }else ++rejected;
            }else{
                if(f.kind==HELLO){
                    uint8_t nonce[16];randomNonce(nonce);
                    if(gate.issue(f,nonce,millis(),WQ_ESPNOW_FLOW,WQ_FLOW_PHYSICAL))transmit(gate.challenge);
                }else if((f.kind==READ_REQUEST||((WQ_ESPNOW_DRYRUN||WQ_ESPNOW_FLOW)&&f.kind==DRY_REQUEST))&&gate.consume(f,millis(),WQ_ESPNOW_DRYRUN,WQ_ESPNOW_FLOW,WQ_FLOW_PHYSICAL)){
                    current=f;phase=ReplyDue;memcpy(out,f.data,f.length);return f.length;
                }else ++rejected;
            }
        }
        return 0;
    }
};
}
#else
namespace wq { using WaterBus=Bus; }
#endif
