#include <Arduino.h>
#include <esp_system.h>
#include "../shared/WaterBus.h"
#include "../shared/SensorRadio.h"
static_assert(WQ_SENSOR_RADIO&&WQ_ESPNOW_READONLY&&!WQ_ENABLE_OUTPUTS&&!WQ_ENABLE_RS485&&!WQ_ESPNOW_FLOW&&!WQ_ESPNOW_DRYRUN,
    "Raw sensor radio must never enable control");
using namespace wq;
WaterBus bus(Serial1);
uint32_t last=0;
#if WQ_ESPNOW_MASTER
static void value(const char* name,uint16_t v){
    Serial.printf(",\"%s\":",name);
    if(v==SENSOR_INVALID)Serial.print("null");else Serial.print(v);
}
void setup(){
    Serial.begin(115200);bus.begin(18,17);
    Serial.println("SENSOR RADIO V1 diagnostics only; no production gateway identity");
}
void loop(){
    if(!elapsed(millis(),last,1000)){delay(1);return;}
    last=millis();uint8_t req[8]={UNIT,3,0,0,0,uint8_t(SENSOR_REGS)},res[64];
    bus.discard();bus.send(req,seal(req,6));const uint32_t start=millis();
    while(!elapsed(millis(),start,180)){
        size_t n=bus.receive(res);
        if(n&&sensorResponse(res,n)){
            const uint16_t age=word(res+13);
            const uint32_t totalAge=uint32_t(age)+uint32_t(millis()-start);
            const bool fresh=age!=SENSOR_INVALID&&totalAge<SENSOR_MAX_AGE;
            Serial.printf("SENSOR DIAG {\"schema\":1,\"source\":\"slave_adc1\",\"peer\":\"%012llx\",\"boot\":%lu,\"sequence\":%lu,\"age_ms\":",
                (unsigned long long)wqkeys::SLAVE_MAC,(unsigned long)word32(res+5),(unsigned long)word32(res+9));
            if(fresh)Serial.print(totalAge);else Serial.print("null");
            value("ph_pin_mv",fresh?word(res+15):SENSOR_INVALID);
            value("tds_pin_mv",fresh?word(res+17):SENSOR_INVALID);
            value("rtd_raw",fresh?word(res+19):SENSOR_INVALID);
            value("rtd_fault",fresh?word(res+21):SENSOR_INVALID);
            Serial.println(",\"ph\":null,\"tds_ppm\":null,\"temperature_c\":null,\"calibrated\":false}");
            return;
        }
        delay(1);
    }
    Serial.println("SENSOR DIAG {\"schema\":1,\"source\":\"slave_adc1\",\"link\":false,\"calibrated\":false}");
}
#else
#include <SPI.h>
#include <Adafruit_MAX31865.h>
#include "../esp32-slave/CameraSession.h"
Adafruit_MAX31865 rtd(10,&SPI);
CameraSession camera;Line cli;SensorRaw sample;bool ready=false;
static uint16_t readMv(uint8_t pin){
    (void)analogReadMilliVolts(pin);uint32_t sum=0;
    for(unsigned i=0;i<8;++i){uint32_t mv=analogReadMilliVolts(pin);if(mv>=3000)return SENSOR_INVALID;sum+=mv;}
    return uint16_t((sum+4)/8);
}
void setup(){
    Serial.begin(115200);bus.begin(9,8);
    pinMode(1,INPUT);pinMode(2,INPUT);analogReadResolution(12);
    analogSetPinAttenuation(1,ADC_11db);analogSetPinAttenuation(2,ADC_11db);
    SPI.begin(12,13,11,10);ready=rtd.begin(MAX31865_3WIRE);if(ready)rtd.enable50Hz(true);
    do{sample.boot=esp_random();}while(!sample.boot);
    Serial.println("SENSOR RADIO V1 slave raw only; capture ID locally; no outputs");
}
void loop(){
    uint8_t req[64],res[29];size_t n=bus.receive(req);
    if(n&&sensorRequest(req,n))bus.send(res,sensorReply(res,sample,millis()));
    if(camera.gate.canArm()&&elapsed(millis(),last,1000)){
        last=millis();sample.phMv=readMv(1);sample.tdsMv=readMv(2);
        sample.rtd=sample.fault=SENSOR_INVALID;
        if(ready){sample.rtd=rtd.readRTD();sample.fault=rtd.readFault();if(sample.fault)rtd.clearFault();}
        sample.sampledAt=millis();if(++sample.sequence==0)++sample.sequence;
    }
    const char* s=cli.read();if(s){
        unsigned long id=0;char extra;
        if(!strcmp(s,"stop"))camera.cancel();
        else if(sscanf(s,"capture %lu %c",&id,&extra)==1&&id&&id<=UINT32_MAX){
            if(!camera.request(uint32_t(id),false))Serial.println("CAM REJECT busy");
        }
    }
    camera.tick();delay(1);
}
#endif
