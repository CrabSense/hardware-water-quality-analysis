#pragma once
#include "Bench.h"
namespace wq {
constexpr uint16_t SENSOR_SCHEMA=1, SENSOR_REGS=12, SENSOR_INVALID=0xffff;
constexpr uint16_t SENSOR_MAX_AGE=3000;
constexpr uint32_t SENSOR_MAGIC=0x57515331u;
struct SensorRaw {
    uint32_t boot=0, sequence=0, sampledAt=0;
    uint16_t phMv=SENSOR_INVALID,tdsMv=SENSOR_INVALID,rtd=SENSOR_INVALID,fault=SENSOR_INVALID;
};
inline void sensorPut32(uint8_t* p,uint32_t v){put(p,uint16_t(v>>16));put(p+2,uint16_t(v));}
inline uint32_t word32(const uint8_t* p){return (uint32_t(word(p))<<16)|word(p+2);}
inline bool sensorRequest(const uint8_t* p,size_t n){
    return n==8&&p[0]==UNIT&&p[1]==3&&word(p+2)==0&&word(p+4)==SENSOR_REGS&&valid(p,n);
}
inline size_t sensorReply(uint8_t* p,const SensorRaw& s,uint32_t now){
    p[0]=UNIT;p[1]=3;p[2]=SENSOR_REGS*2;
    put(p+3,SENSOR_SCHEMA);sensorPut32(p+5,s.boot);sensorPut32(p+9,s.sequence);
    uint32_t age=now-s.sampledAt;
    const bool fresh=s.sequence&&age<SENSOR_MAX_AGE;
    put(p+13,fresh?uint16_t(age):SENSOR_INVALID);
    put(p+15,fresh?s.phMv:SENSOR_INVALID);put(p+17,fresh?s.tdsMv:SENSOR_INVALID);
    put(p+19,fresh?s.rtd:SENSOR_INVALID);put(p+21,fresh?s.fault:SENSOR_INVALID);
    put(p+23,0);put(p+25,0);
    return seal(p,27);
}
inline bool sensorResponse(const uint8_t* p,size_t n){
    if(n!=29||p[0]!=UNIT||p[1]!=3||p[2]!=24||!valid(p,n)||word(p+3)!=SENSOR_SCHEMA||
       !word32(p+5)||word(p+23)||word(p+25))return false;
    const auto age=word(p+13),ph=word(p+15),tds=word(p+17),rtd=word(p+19),fault=word(p+21);
    if(age==SENSOR_INVALID)return ph==SENSOR_INVALID&&tds==SENSOR_INVALID&&rtd==SENSOR_INVALID&&fault==SENSOR_INVALID;
    return word32(p+9)&&age<SENSOR_MAX_AGE&&(ph<3000||ph==SENSOR_INVALID)&&(tds<3000||tds==SENSOR_INVALID)
        &&((rtd<=32767&&fault<=255)||(rtd==SENSOR_INVALID&&fault==SENSOR_INVALID));
}
}
