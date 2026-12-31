#pragma once
#include "Bench.h"
#include "PortMap.h"
namespace wq {
// Local disconnected-load commissioning, not the production actuator backend.
struct GpioBench {
    bool master, configured, armed=false;
    uint8_t channel=0;
    uint32_t armedAt=0, started=0;
    uint16_t duration=0;
    explicit GpioBench(bool m,bool c):master(m),configured(c){}
    bool assigned(unsigned ch) const {return master?relayAssigned(ch):pumpAssigned(ch);}
    void stop(){armed=false;channel=0;duration=0;}
    void tick(uint32_t now){
        if(armed&&elapsed(now,armedAt,30000))stop();
        else if(channel&&elapsed(now,started,duration))stop(); // one pulse per local arm
    }
    bool arm(uint32_t now){tick(now);if(!configured||armed||channel)return false;armed=true;armedAt=now;return true;}
    bool pulse(unsigned ch,unsigned ms,uint32_t now){
        tick(now);
        if(!configured||!armed||channel||!assigned(ch)||ms<250||ms>10000||uint32_t(now-armedAt)+ms>30000)return false;
        channel=uint8_t(ch);duration=uint16_t(ms);started=now;return true;
    }
};
}
