#pragma once
#include "DosingCalibration.h"
namespace wq {
// Counts at the outlet for one continuous pulse, not mL or counts per motor turn.
// Only the standalone USB pair recognises these two separate command ranges.
constexpr uint16_t DROP_COMMAND_BASE=0x300, CHECK_DROP_BASE=0x400;
constexpr uint32_t DROP_SCHEMA=0x44525001;
struct DropCalibration {
    uint32_t loMs=0,lo=0,hiMs=0,hi=0,checkMs=0,check=0;
    bool matches(uint32_t ms,uint32_t count)const{
        // Compare the unrounded interpolation: rounding to one drop could
        // otherwise hide large errors at small doses.
        const uint64_t span=hiMs-loMs;
        const uint64_t expected=lo*span+uint64_t(ms-loMs)*(hi-lo);
        const uint64_t measured=count*span;
        const uint64_t error=expected>measured?expected-measured:measured-expected;
        return error*100<=expected*CAL_VERIFY_PERCENT;
    }
    bool valid()const{
        return loMs>=CAL_MIN_MS&&hiMs<=MAX_PULSE_MS&&hiMs>loMs&&hiMs-loMs>=CAL_MIN_SPAN_MS
            &&lo>0&&hi>lo&&hi<=UINT16_MAX&&checkMs>loMs&&checkMs<hiMs
            &&check>lo&&check<hi&&matches(checkMs,check);
    }
    bool duration(uint32_t count,uint16_t& ms)const{
        ms=0;
        if(!valid()||count<lo||count>hi)return false;
        const uint32_t delta=hi-lo;
        const uint32_t t=loMs+uint32_t((uint64_t(count-lo)*(hiMs-loMs)+delta/2)/delta);
        if(t<loMs||t>hiMs||!matches(t,count))return false;
        ms=uint16_t(t);return true;
    }
    bool fitCounts(const uint32_t (&v)[11]){
        // CH, short ms + three counts, long ms + three counts, independent check.
        const uint32_t a[3]={v[2],v[3],v[4]},b[3]={v[6],v[7],v[8]};
        *this=DropCalibration{};
        loMs=v[1];hiMs=v[5];checkMs=v[9];check=v[10];
        return v[0]>=1&&v[0]<=7&&meanRepeat(a,lo)&&meanRepeat(b,hi)&&valid();
    }
    void encode(uint8_t ch,uint8_t (&data)[CAL_BYTES])const{
        put32(data,DROP_SCHEMA);put32(data+4,ch);
        put32(data+8,loMs);put32(data+12,lo);put32(data+16,hiMs);put32(data+20,hi);
        put32(data+24,checkMs);put32(data+28,check);put32(data+32,crc(data,32));
    }
    bool decode(uint8_t ch,const uint8_t (&data)[CAL_BYTES]){
        if(!ch||ch>7||get32(data)!=DROP_SCHEMA||get32(data+4)!=ch||get32(data+32)!=crc(data,32))return false;
        DropCalibration d;
        d.loMs=get32(data+8);d.lo=get32(data+12);d.hiMs=get32(data+16);d.hi=get32(data+20);
        d.checkMs=get32(data+24);d.check=get32(data+28);
        if(!d.valid())return false;
        *this=d;return true;
    }
};
}
