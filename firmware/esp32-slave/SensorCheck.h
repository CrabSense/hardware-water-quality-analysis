#pragma once
#include <Arduino.h>
#include <Adafruit_MAX31865.h>
#include "../shared/Hardware.h"
#ifndef WQ_SLAVE_SENSOR_CHECK
#define WQ_SLAVE_SENSOR_CHECK 0
#endif
static_assert(!WQ_SLAVE_SENSOR_CHECK||(!WQ_ENABLE_OUTPUTS&&!WQ_ENABLE_RS485&&!WQ_ESPNOW_READONLY&&!WQ_ESPNOW_FLOW),
    "Sensor commissioning is local-only and must not drive outputs or use radio");
namespace wq {
inline void sensorCheckBegin(bool ready,int wires,float ref){
#if WQ_SLAVE_SENSOR_CHECK
    pinMode(1,INPUT);pinMode(2,INPUT);
    analogReadResolution(12);
    analogSetPinAttenuation(1,ADC_11db);analogSetPinAttenuation(2,ADC_11db);
    Serial.printf("SENSOR CHECK local raw only GPIO1=pH GPIO2=TDS RTD_INIT=%u WIRES=%d RREF_ASSUMED=%.1f\n",
                  unsigned(ready),wires,ref);
#else
    (void)ready;(void)wires;(void)ref;
#endif
}
#if WQ_SLAVE_SENSOR_CHECK
inline float sensorCheckVolts(uint8_t pin){
    (void)analogReadMilliVolts(pin);
    uint32_t sum=0;
    for(unsigned i=0;i<8;++i){
        uint32_t mv=analogReadMilliVolts(pin);
        if(mv>=3000)return NAN;
        sum+=mv;
    }
    return float(sum)/8000.0f;
}
#endif
inline void sensorCheckRead(Adafruit_MAX31865& rtd,bool ready,float ref){
#if WQ_SLAVE_SENSOR_CHECK
    const float phV=sensorCheckVolts(1),tdsV=sensorCheckVolts(2);
    Serial.printf("SENSOR RAW ph_pin_v=%.4f tds_pin_v=%.4f\n",phV,tdsV);
    if(!ready){Serial.println("RTD RAW unavailable");return;}
    const uint16_t raw=rtd.readRTD();
    const uint8_t fault=rtd.readFault();
    const float ratio=float(raw)/32768.0f;
    const float c=rtd.calculateTemperature(raw,100.0f,ref);
    Serial.printf("RTD RAW=%u RATIO=%.6f OHMS_ASSUMED=%.3f TEMP_DIAGNOSTIC=%.2f FAULT=0x%02X\n",
                  unsigned(raw),ratio,ratio*ref,c,unsigned(fault));
    if(fault)rtd.clearFault();
#else
    (void)rtd;(void)ready;(void)ref;
#endif
}
}
