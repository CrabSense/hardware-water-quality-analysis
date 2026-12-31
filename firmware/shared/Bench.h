#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "PortMap.h"

namespace wq {
constexpr uint16_t MAX_PULSE_MS = 10000;
constexpr uint16_t MAX_PRIME_MS = 60000;
constexpr uint16_t PRIME_COMMAND_BASE = 0x7000;
constexpr uint32_t LINK_LEASE_MS = 1500;
constexpr uint32_t ARM_LEASE_MS = 30000;
constexpr uint8_t UNIT = 1;
constexpr uint16_t INVALID_TEMP = 0x8000;
inline bool elapsed(uint32_t now,uint32_t start,uint32_t interval) {
    return uint32_t(now-start)>=interval;
}
inline uint16_t crc(const uint8_t* p,size_t n) {
    uint16_t c=0xffff;
    for(size_t i=0;i<n;++i){ c^=p[i]; for(int j=0;j<8;++j)c=(c&1)?(c>>1)^0xa001:c>>1; }
    return c;
}
inline uint16_t word(const uint8_t* p){return (uint16_t(p[0])<<8)|p[1];}
inline void put(uint8_t* p,uint16_t x){p[0]=x>>8;p[1]=x&255;}
inline size_t seal(uint8_t* p,size_t n){uint16_t c=crc(p,n);p[n]=c&255;p[n+1]=c>>8;return n+2;}
inline bool valid(const uint8_t* p,size_t n){return n>=4&&crc(p,n-2)==(uint16_t(p[n-2])|(uint16_t(p[n-1])<<8));}
struct Gate {
    bool priming=false; bool armed=false; uint8_t channel=0; uint32_t armedAt=0, started=0; uint16_t duration=0;
    // Only the dedicated master rinse command may add Y3/Y4/Y5 to a Y6 pulse.
    uint8_t openDrains=0;
    uint16_t pumpMs=0,closeAtMs[3]={};
    uint8_t outputMask()const{return channel&&channel<=8?uint8_t(openDrains|(1u<<(channel-1))):0;}
    void arm(uint32_t now){stop();armed=true;armedAt=now;}
    void stop(){channel=0;duration=0;priming=false;openDrains=0;pumpMs=0;}
    void disarm(){stop();armed=false;}
    bool pulse(uint8_t ch,uint16_t ms,uint8_t limit,uint32_t now){
        tick(now);
        if(!armed||channel||ch<1||ch>limit||!ms||ms>MAX_PULSE_MS)return false;
        if(uint32_t(now-armedAt)+ms>ARM_LEASE_MS)return false;
        channel=ch;started=now;duration=ms;return true;
    }
    bool rinse(uint32_t fill,uint32_t y3,uint32_t y4,uint32_t y5,uint32_t now){
        // Keep the existing pulse and arm limits on each valve, including the fill.
        const uint32_t tails[]={y3,y4,y5};
        if(!fill||fill>=MAX_PULSE_MS)return false;
        uint32_t longest=0;
        for(auto tail:tails){
            if(!tail||tail>MAX_PULSE_MS-fill)return false;
            if(tail>longest)longest=tail;
        }
        if(!pulse(RINSE_RELAY,uint16_t(fill+longest),8,now))return false;
        pumpMs=uint16_t(fill);
        for(unsigned i=0;i<3;i++){
            closeAtMs[i]=uint16_t(fill+tails[i]);
            openDrains|=uint8_t(1u<<(i+2));
        }
        return true;
    }
    bool prime(uint8_t ch,uint16_t ms,uint32_t now){
        tick(now);if(!armed||channel||ch<1||ch>7||!ms||ms>MAX_PRIME_MS)return false;
        priming=true;channel=ch;started=now;duration=ms;return true;
    }
    void tick(uint32_t now){if(priming){if(elapsed(now,started,duration))disarm();return;}if(armed&&elapsed(now,armedAt,ARM_LEASE_MS))disarm();
        else if(channel&&elapsed(now,started,duration))stop();
        else if(openDrains&&elapsed(now,started,pumpMs)){
            // Keep the first open valve as the legacy single-channel indication.
            channel=0;
            for(unsigned i=0;i<3;i++){
                if(elapsed(now,started,closeAtMs[i]))openDrains&=uint8_t(~(1u<<(i+2)));
                else if(!channel)channel=uint8_t(i+3);
            }
        }
    }
};
struct Replay {
    bool seen=false,ackValid=false; uint16_t seq=0,ch=0,ms=0;
    bool identical(uint16_t s,uint16_t c,uint16_t d)const{return seen&&ackValid&&seq==s&&ch==c&&ms==d;}
    bool conflict(uint16_t s)const{return seen&&seq==s;}
    void invalidateMotionReplay(){if(seen&&ch!=0)ackValid=false;}
    void save(uint16_t s,uint16_t c,uint16_t d){seen=true;ackValid=true;seq=s;ch=c;ms=d;}
};
inline bool parsePulse(const char* line,const char* prefix,unsigned& ch,unsigned& ms){
    size_t n=strlen(prefix);
    if(strncmp(line,prefix,n)||line[n]!=' ')return false;
    char extra; return sscanf(line+n+1,"%u %u %c",&ch,&ms,&extra)==2;
}
}
