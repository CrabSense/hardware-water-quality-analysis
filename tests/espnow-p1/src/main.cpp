// P1 radio diagnostic only. Disconnect all actuator load power before bench use.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <cstring>

static_assert(WQ_ENABLE_OUTPUTS == 0, "Radio bench only");
constexpr uint8_t CHANNEL=6;
constexpr uint32_t MAGIC=0x57515031u, PING=1, ACK=2;
constexpr uint32_t INTERVAL=1000, TIMEOUT=700;
const uint8_t broadcast[6]={255,255,255,255,255,255};
struct Packet { uint32_t magic,kind,session,seq; };
static_assert(sizeof(Packet)==16,"Packet layout");
struct Event { uint8_t mac[6]; Packet p; };
QueueHandle_t inbox=nullptr;
bool ready=false;

void printMac(const uint8_t* m) {
    Serial.printf("%02X:%02X:%02X:%02X:%02X:%02X",
        unsigned(m[0]),unsigned(m[1]),unsigned(m[2]),unsigned(m[3]),unsigned(m[4]),unsigned(m[5]));
}
void onReceive(const uint8_t* mac,const uint8_t* data,int len) {
    if(!inbox||!mac||!data||len!=int(sizeof(Packet)))return;
    Event e{};
    memcpy(e.mac,mac,6);memcpy(&e.p,data,sizeof(e.p));
    if(e.p.magic!=MAGIC||!e.p.session||!e.p.seq||(e.p.kind!=PING&&e.p.kind!=ACK))return;
    // Wi-Fi task: no blocking, printing or sending.
    xQueueSend(inbox,&e,0);
}
bool check(const char* name,esp_err_t rc) {
    if(rc==ESP_OK)return true;
    Serial.printf("RADIO_ERROR %s: %s (%d)\n",name,esp_err_to_name(rc),int(rc));
    return false;
}
bool addPeer(const uint8_t* mac) {
    if(esp_now_is_peer_exist(mac))return true;
    esp_now_peer_info_t peer{};
    memcpy(peer.peer_addr,mac,6);peer.channel=CHANNEL;peer.ifidx=WIFI_IF_STA;
    peer.encrypt=false; // Test-only; not suitable for actuator commands.
    return check("add_peer",esp_now_add_peer(&peer));
}
bool initRadio() {
    if(!WiFi.mode(WIFI_STA)){Serial.println("INIT_ERROR WIFI_STA");return false;}
    WiFi.disconnect(false,false);
    if(!check("power_save",esp_wifi_set_ps(WIFI_PS_NONE)))return false;
    if(!check("channel",esp_wifi_set_channel(CHANNEL,WIFI_SECOND_CHAN_NONE)))return false;
    inbox=xQueueCreate(16,sizeof(Event));
    if(!inbox){Serial.println("INIT_ERROR queue");return false;}
    if(!check("esp_now_init",esp_now_init()))return false;
    if(!check("recv_callback",esp_now_register_recv_cb(onReceive)))return false;
    return !BENCH_MASTER||addPeer(broadcast);
}
uint32_t session=0,seq=0,lastSend=0,sentAt=0,sent=0,passed=0,failed=0;
bool pending=false,peerLocked=false;
uint8_t expectedPeer[6]{};
void result(const char* label,uint32_t rtt) {
    Serial.printf("%s seq=%lu rtt_ms=%lu RESULT=%lu/%lu FAIL=%lu\n",
        label,(unsigned long)seq,(unsigned long)rtt,(unsigned long)passed,
        (unsigned long)sent,(unsigned long)failed);
}
void lockPeer(const uint8_t* mac) {
    memcpy(expectedPeer,mac,6);peerLocked=true;
    Serial.print("PEER_LOCK ");printMac(expectedPeer);Serial.println();
}
void masterTick() {
    Event e{};
    while(xQueueReceive(inbox,&e,0)==pdTRUE) {
        if(e.p.kind!=ACK||!pending||e.p.session!=session||e.p.seq!=seq)continue;
        uint32_t rtt=millis()-sentAt;
        if(rtt>=TIMEOUT||(peerLocked&&memcmp(expectedPeer,e.mac,6)))continue;
        if(!peerLocked)lockPeer(e.mac);
        pending=false;++passed;result("ACK PASS",rtt);
    }
    uint32_t now=millis();
    if(pending&&now-sentAt>=TIMEOUT){pending=false;++failed;result("ACK TIMEOUT",now-sentAt);}
    if(!pending&&now-lastSend>=INTERVAL) {
        if(++seq==0)++seq;
        ++sent;lastSend=sentAt=now;
        Packet p{MAGIC,PING,session,seq};
        const uint8_t* dest=peerLocked?expectedPeer:broadcast;
        pending=addPeer(dest)&&esp_now_send(dest,reinterpret_cast<const uint8_t*>(&p),sizeof(p))==ESP_OK;
        if(!pending){++failed;result("SEND_ERROR",0);}
        else Serial.printf("PING seq=%lu\n",(unsigned long)seq);
    }
}
uint32_t pingCount=0;
void slaveTick() {
    Event e{};
    while(xQueueReceive(inbox,&e,0)==pdTRUE) {
        if(e.p.kind!=PING||(peerLocked&&memcmp(expectedPeer,e.mac,6)))continue;
        if(!addPeer(e.mac))continue;
        if(!peerLocked)lockPeer(e.mac);
        Serial.printf("PING RX seq=%lu count=%lu\n",(unsigned long)e.p.seq,(unsigned long)++pingCount);
        Packet ack{MAGIC,ACK,e.p.session,e.p.seq};
        esp_err_t rc=esp_now_send(e.mac,reinterpret_cast<const uint8_t*>(&ack),sizeof(ack));
        Serial.printf("ACK %s seq=%lu\n",rc==ESP_OK?"QUEUED":"SEND_ERROR",(unsigned long)e.p.seq);
    }
}
void setup() {
    Serial.begin(115200);delay(500);
    Serial.println("WATERBENCH ESP-NOW P1: RADIO ONLY; NO OUTPUT CONTROL");
    ready=initRadio();if(!ready)return;
    uint8_t mac[6]{};
    if(!check("mac",esp_wifi_get_mac(WIFI_IF_STA,mac))){ready=false;return;}
    Serial.printf("READY role=%s channel=%u MAC=",BENCH_MASTER?"MASTER":"SLAVE",unsigned(CHANNEL));
    printMac(mac);Serial.println();
    do{session=esp_random();}while(!session);
    lastSend=millis();
}
void loop() {
    if(ready){if(BENCH_MASTER)masterTick();else slaveTick();}
    delay(2);
}
