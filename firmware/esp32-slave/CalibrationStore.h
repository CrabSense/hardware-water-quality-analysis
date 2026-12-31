#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include "../shared/DosingCalibration.h"
#if defined(WQ_USB_BENCH)
#include "../shared/DropCalibration.h"
#endif
namespace wq {
class CalibrationStore {
    Preferences prefs;
    bool ready=false;
    Calibration active[7],draft[7];
#if defined(WQ_USB_BENCH)
    DropCalibration drops[7];
    static void dropKey(uint8_t ch,char (&name)[8]){snprintf(name,sizeof(name),"drop%u",unsigned(ch));}
    bool saveDrops(const uint32_t (&v)[11]){
        DropCalibration d;
        if(!ready||!d.fitCounts(v))return false;
        const uint8_t ch=uint8_t(v[0]);
        char name[8];dropKey(ch,name);
        uint8_t data[CAL_BYTES],readback[CAL_BYTES];d.encode(ch,data);
        if(prefs.putBytes(name,data,sizeof(data))!=sizeof(data))return false;
        drops[ch-1]=DropCalibration{};
        if(prefs.getBytes(name,readback,sizeof(readback))==sizeof(data)&&
           !memcmp(data,readback,sizeof(data))&&drops[ch-1].decode(ch,readback))return true;
        prefs.remove(name);return false;
    }
#endif
    static void key(uint8_t ch,char (&name)[8]){snprintf(name,sizeof(name),"pump%u",unsigned(ch));}
public:
    void begin(){
        ready=prefs.begin(WQ_FLOW_SIMULATED?"wq-sim-dose":"wq-dose-v1",false);
        if(!ready)return;
        for(uint8_t ch=1;ch<=7;++ch){
            char name[8];key(ch,name);uint8_t b[CAL_BYTES];
            if(prefs.isKey(name)&&prefs.getBytesLength(name)==sizeof(b)&&prefs.getBytes(name,b,sizeof(b))==sizeof(b))
                decodeCalibration(b,ch,active[ch-1]);
#if defined(WQ_USB_BENCH)
            dropKey(ch,name);
            if(prefs.isKey(name)&&prefs.getBytesLength(name)==sizeof(b)&&prefs.getBytes(name,b,sizeof(b))==sizeof(b))
                drops[ch-1].decode(ch,b);
#endif
        }
    }
    uint16_t mask()const{
        uint16_t m=0;
        for(uint8_t i=0;i<7;++i)if(active[i].valid())m|=uint16_t(1u<<i);
        return m;
    }
    bool duration(uint8_t ch,uint32_t ul,uint16_t& ms)const{
        ms=0;return ch>=1&&ch<=7&&active[ch-1].duration(ul,ms);
    }
#if defined(WQ_USB_BENCH)
    uint16_t dropMask()const{
        uint16_t m=0;
        for(unsigned i=0;i<7;i++)if(drops[i].valid())m|=uint16_t(1u<<i);
        return m;
    }
    bool dropDuration(uint8_t ch,uint16_t count,uint16_t& ms)const{
        ms=0;return ch>=1&&ch<=7&&drops[ch-1].duration(count,ms);
    }
    void printDrops()const{
        for(unsigned i=0;i<7;i++){
            const auto& d=drops[i];
            benchConsole.printf("DROP CH%u %u %u %u %u %u %u\n",i+1,unsigned(d.loMs),unsigned(d.lo),
                unsigned(d.hiMs),unsigned(d.hi),unsigned(d.checkMs),unsigned(d.check));
        }
    }
#endif
    bool clear(uint8_t ch){
        if(ch<1||ch>7)return false;
        active[ch-1]=Calibration{};draft[ch-1]=Calibration{};
        if(!ready)return false;
        char name[8];key(ch,name);
        return !prefs.isKey(name)||prefs.remove(name);
    }
    bool stage(uint8_t ch,uint32_t low,const uint32_t (&a)[3],uint32_t high,const uint32_t (&b)[3]){
        if(ch<1||ch>7)return false;
        // Invalidate previously active data before any new calibration attempt.
        if(!clear(ch))return false;
        return fit(low,a,high,b,draft[ch-1]);
    }
    bool verify(uint8_t ch,uint32_t ms,uint32_t ul){
        if(!ready||ch<1||ch>7)return false;
        Calibration c=draft[ch-1];c.checkMs=ms;c.checkUl=ul;
        if(!c.valid())return false;
        uint8_t data[CAL_BYTES],readback[CAL_BYTES];encodeCalibration(c,ch,data);
        char name[8];key(ch,name);
        if(prefs.putBytes(name,data,sizeof(data))!=sizeof(data)||
           prefs.getBytes(name,readback,sizeof(readback))!=sizeof(readback)||
           memcmp(data,readback,sizeof(data))||!decodeCalibration(readback,ch,active[ch-1])){
            active[ch-1]=Calibration{};prefs.remove(name);return false;
        }
        draft[ch-1]=Calibration{};return true;
    }
    void print()const{
#if defined(WQ_USB_BENCH)
        printDrops();
#endif
        benchConsole.printf("CAL mask=0x%02x storage=%s\n",unsigned(mask()),ready?"ready":"error");
        for(unsigned i=0;i<7;++i){
            const auto& c=active[i];
            benchConsole.printf("CAL CH%u %s lo_ms=%lu lo_ul=%lu hi_ms=%lu hi_ul=%lu check_ms=%lu check_ul=%lu draft=%u\n",
                i+1,c.valid()?"verified":"unverified",(unsigned long)c.loMs,(unsigned long)c.loUl,
                (unsigned long)c.hiMs,(unsigned long)c.hiUl,(unsigned long)c.checkMs,(unsigned long)c.checkUl,unsigned(draft[i].fitted()));
        }
    }
    bool handle(const char* s){
        if(!strcmp(s,"cal list")){print();return true;}
#if defined(WQ_USB_BENCH)
        uint32_t counts[11]={};
        if(parseNumbers(s,"cal drops",counts,11)){
            benchConsole.println(saveDrops(counts)?"CAL DROPS VERIFIED":"CAL ERROR invalid_drop_calibration_or_storage");
            return true;
        }
#endif
        uint32_t v[9]={};
        if(parseNumbers(s,"cal clear",v,1)){
            benchConsole.println(v[0]>=1&&v[0]<=7&&clear(uint8_t(v[0]))?"CAL CLEARED":"CAL ERROR clear_failed");return true;
        }
        if(parseNumbers(s,"cal fit",v,9)){
            uint32_t a[3]={v[2],v[3],v[4]},b[3]={v[6],v[7],v[8]};
            benchConsole.println(v[0]>=1&&v[0]<=7&&stage(uint8_t(v[0]),v[1],a,v[5],b)?"CAL FITTED verify_required":"CAL ERROR invalid_fit_or_storage");return true;
        }
        if(parseNumbers(s,"cal verify",v,3)){
            benchConsole.println(v[0]>=1&&v[0]<=7&&verify(uint8_t(v[0]),v[1],v[2])?"CAL VERIFIED":"CAL ERROR invalid_check_or_storage");return true;
        }
        return false;
    }
};
}
