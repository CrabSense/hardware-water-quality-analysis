#include <Arduino.h>
#include <esp_task_wdt.h>
#include "../shared/Hardware.h"
#include "../shared/PortMap.h"
#include "../shared/GpioBench.h"

#ifndef WQ_GPIO_BENCH_ACTIVE_LEVEL
#define WQ_GPIO_BENCH_ACTIVE_LEVEL -1
#endif
#ifndef WQ_GPIO_BENCH_MASTER
#error "Select GPIO commissioning role"
#endif
static_assert(!WQ_ENABLE_OUTPUTS&&!WQ_ENABLE_RS485,"Isolated GPIO bench only");
static_assert(WQ_GPIO_BENCH_ACTIVE_LEVEL>=-1&&WQ_GPIO_BENCH_ACTIVE_LEVEL<=1,"Use -1, 0 or 1");
using namespace wq;
constexpr bool master=WQ_GPIO_BENCH_MASTER;
constexpr bool configured=WQ_GPIO_BENCH_ACTIVE_LEVEL>=0;
static_assert(!master || !configured, "EITEK relay outputs are locked in GPIO bench mode");
const uint8_t* pins=master?EITEK_RELAYS:SLAVE_PUMPS;
GpioBench bench(master,configured);Line cli;
uint8_t applied=0;
bool watchdogReady=false;
void off(){
    if(configured)for(unsigned i=0;i<8;++i)digitalWrite(pins[i],!WQ_GPIO_BENCH_ACTIVE_LEVEL);
    applied=0;
}
void apply(){
    if(!configured||applied==bench.channel)return;
    off();
    if(bench.channel){digitalWrite(pins[bench.channel-1],WQ_GPIO_BENCH_ACTIVE_LEVEL);applied=bench.channel;}
}
void status(){
    Serial.printf("GPIO BENCH role=%s configured=%u active_level=%d armed=%u ch=%u watchdog=%u\n",
        master?"MASTER":"SLAVE",unsigned(configured),int(WQ_GPIO_BENCH_ACTIVE_LEVEL),
        unsigned(bench.armed),unsigned(bench.channel),unsigned(watchdogReady));
}
void setup(){
    if(configured){for(unsigned i=0;i<8;++i){digitalWrite(pins[i],!WQ_GPIO_BENCH_ACTIVE_LEVEL);pinMode(pins[i],OUTPUT);}off();}
    Serial.begin(115200);
    esp_err_t rc=esp_task_wdt_init(3,true);
    if(rc==ESP_OK){rc=esp_task_wdt_status(nullptr);if(rc==ESP_ERR_NOT_FOUND)rc=esp_task_wdt_add(nullptr);}
    watchdogReady=rc==ESP_OK;
    Serial.println("GPIO BENCH LOCAL ONLY; DISCONNECT ALL ACTUATOR LOADS; NO RADIO");
    status();
    for(unsigned i=0;i<8;++i)Serial.printf("GPIO MAP ch=%u gpio=%u assigned=%u\n",i+1,unsigned(pins[i]),unsigned(bench.assigned(i+1)));
}
void loop(){
    if(!watchdogReady||esp_task_wdt_reset()!=ESP_OK){bench.stop();off();delay(10);return;}
    uint8_t previous=bench.channel;
    bench.tick(millis());apply();
    if(previous&&!bench.channel)Serial.println("GPIO TIMER OFF disarmed");
    const char* s=cli.read();
    if(s){
        unsigned ch=0,ms=0;
        if(!strcmp(s,"gpio status"))status();
        else if(!strcmp(s,"gpio stop")||!strcmp(s,"stop")){bench.stop();off();Serial.println("GPIO STOP OFF");}
        else if(!strcmp(s,"gpio arm LOADS_DISCONNECTED")){
            Serial.println(bench.arm(millis())?"GPIO ARM ACK":"GPIO REJECT arm");
        }else if(parsePulse(s,"gpio pulse",ch,ms)){
            if(bench.pulse(ch,ms,millis())){apply();Serial.printf("GPIO PULSE ACK ch=%u ms=%u\n",ch,ms);}
            else Serial.println("GPIO REJECT pulse");
        }else Serial.println("GPIO REJECT syntax");
    }
    delay(1);
}
