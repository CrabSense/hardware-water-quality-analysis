#pragma once
#include <Arduino.h>
#include <Adafruit_MAX31865.h>
#include "../shared/Hardware.h"
#include "../shared/PortMap.h"
#ifndef WQ_SLAVE_SENSOR_CHECK
#define WQ_SLAVE_SENSOR_CHECK 0
#endif
#ifndef WQ_WIFI_SENSOR_RAW
#define WQ_WIFI_SENSOR_RAW 0
#endif
#ifndef WQ_WIFI_PT100_DIAG
#define WQ_WIFI_PT100_DIAG 0
#endif
static_assert(!WQ_SLAVE_SENSOR_CHECK||(!WQ_ENABLE_OUTPUTS&&!WQ_ENABLE_RS485&&!WQ_ESPNOW_READONLY&&!WQ_ESPNOW_FLOW),
    "Sensor commissioning is local-only and must not drive outputs or use radio");
#if WQ_WIFI_SENSOR_RAW
static_assert(WQ_WIFI_TRANSPORT&&!WQ_WIFI_MASTER&&!WQ_SLAVE_SENSOR_CHECK&&
    !WQ_ENABLE_RS485&&((!WQ_ENABLE_OUTPUTS&&!WQ_ESPNOW_READONLY&&!WQ_ESPNOW_FLOW)||(WQ_FLOW_PHYSICAL&&WQ_FLOW_HARDWARE_CONFIRMED)),
    "Wi-Fi RAW sensors require isolated commissioning or verified physical flow");
#endif
namespace wq {
constexpr uint8_t PH_ADC_PIN=SLAVE_PH_ADC, TDS_ADC_PIN=SLAVE_TDS_ADC;
inline void sensorAdcBegin(){
#if WQ_SLAVE_SENSOR_CHECK || WQ_WIFI_SENSOR_RAW
    pinMode(PH_ADC_PIN,INPUT);pinMode(TDS_ADC_PIN,INPUT);
    analogReadResolution(12);
    analogSetPinAttenuation(PH_ADC_PIN,ADC_11db);analogSetPinAttenuation(TDS_ADC_PIN,ADC_11db);
#endif
}
inline void sensorCheckBegin(bool ready,int wires,float ref){
#if WQ_SLAVE_SENSOR_CHECK
    benchConsole.printf("SENSOR CHECK local raw only GPIO1=pH GPIO2=TDS RTD_INIT=%u WIRES=%d RREF_ASSUMED=%.1f\n",
                  unsigned(ready),wires,ref);
#else
    (void)ready;(void)wires;(void)ref;
#endif
}
#if WQ_SLAVE_SENSOR_CHECK || WQ_WIFI_SENSOR_RAW
inline float sensorPinMillivolts(uint8_t pin){
    (void)analogReadMilliVolts(pin);
    uint32_t sum=0;
    for(unsigned i=0;i<8;++i){
        uint32_t mv=analogReadMilliVolts(pin);
        if(mv>=3000)return NAN;
        sum+=mv;
    }
    return float(sum)/8.0f;
}
#endif
#if WQ_WIFI_SENSOR_RAW
inline void sendWifiSensorRaw(Adafruit_MAX31865& rtd, bool ready){
    static uint32_t boot=0, sequence=0;
    if(benchConsole.availableForWrite()<512)return;
    if(!boot||sequence==UINT32_MAX){
        do { boot=esp_random(); } while(!boot);
        sequence=0;
    }
    const float ph=sensorPinMillivolts(PH_ADC_PIN),tds=sensorPinMillivolts(TDS_ADC_PIN);
    char phValue[8]="null",tdsValue[8]="null";
    if(isfinite(ph))snprintf(phValue,sizeof(phValue),"%d",int(ph));
    if(isfinite(tds))snprintf(tdsValue,sizeof(tdsValue),"%d",int(tds));
    const char* rtdFields="\"rtd_raw\":null,\"rtd_fault\":null";
#if WQ_WIFI_PT100_DIAG
    // begin() always returns true in Adafruit MAX31865 1.6.2. Verify SPI by
    // reading back distinct thresholds before accepting a conversion.
    constexpr unsigned schema=2;
    char diagnostic[112];
    if(ready){
        rtd.setThresholds(0,0xfffe);
        ready=rtd.getLowerThreshold()==0 && rtd.getUpperThreshold()==0xfffe;
    }
    if(ready){
        const uint16_t raw=rtd.readRTD();
        uint8_t fault=rtd.readFault(MAX31865_FAULT_NONE);
        fault|=rtd.readFault(MAX31865_FAULT_AUTO);
        rtd.enableBias(false);
        if(fault)rtd.clearFault();
        snprintf(diagnostic,sizeof(diagnostic),
            "\"rtd_raw\":%u,\"rtd_fault\":%u,\"rtd_spi_ok\":true,\"rtd_wires\":%u",
            unsigned(raw),unsigned(fault),unsigned(WQ_PT100_WIRES));
    }else{
        snprintf(diagnostic,sizeof(diagnostic),
            "\"rtd_raw\":null,\"rtd_fault\":null,\"rtd_spi_ok\":false,\"rtd_wires\":%u",
            unsigned(WQ_PT100_WIRES));
    }
    rtdFields=diagnostic;
#else
    constexpr unsigned schema=1;
    (void)rtd;(void)ready;
#endif
    benchConsole.printf("SENSOR DIAG {\"schema\":%u,\"source\":\"slave_adc1\",\"calibrated\":false,"
        "\"peer\":\"%012llx\",\"boot\":%lu,\"sequence\":%lu,\"age_ms\":0,"
        "\"ph_pin_mv\":%s,\"tds_pin_mv\":%s,%s,"
        "\"ph\":null,\"tds_ppm\":null,\"temperature_c\":null}\n",
        schema,(unsigned long long)(ESP.getEfuseMac()&0xffffffffffffULL),
        (unsigned long)boot,(unsigned long)++sequence,phValue,tdsValue,rtdFields);
}
#endif
inline void sensorCheckRead(Adafruit_MAX31865& rtd,bool ready,float ref){
#if WQ_SLAVE_SENSOR_CHECK
    const float phV=sensorPinMillivolts(PH_ADC_PIN)/1000.0f,tdsV=sensorPinMillivolts(TDS_ADC_PIN)/1000.0f;
    benchConsole.printf("SENSOR RAW ph_pin_v=%.4f tds_pin_v=%.4f\n",phV,tdsV);
    if(!ready){benchConsole.println("RTD RAW unavailable");return;}
    const uint16_t raw=rtd.readRTD();
    const uint8_t fault=rtd.readFault();
    const float ratio=float(raw)/32768.0f;
    const float c=rtd.calculateTemperature(raw,100.0f,ref);
    benchConsole.printf("RTD RAW=%u RATIO=%.6f OHMS_ASSUMED=%.3f TEMP_DIAGNOSTIC=%.2f FAULT=0x%02X\n",
                  unsigned(raw),ratio,ratio*ref,c,unsigned(fault));
    if(fault)rtd.clearFault();
#else
    (void)rtd;(void)ready;(void)ref;
#endif
}
}
