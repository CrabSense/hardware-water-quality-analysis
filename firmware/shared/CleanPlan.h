#pragma once
#include "Bench.h"
#include "PortMap.h"
namespace wq {
constexpr uint8_t ALL_VIALS=7;
constexpr uint32_t CLEAN_WAIT_MS=120000,CLEAN_LIMIT_MS=1800000,CLEAN_SOAK_MS=60000;
constexpr uint8_t CLEAN_PASSES=2,CLEAN_ML_PER_VIAL=10;
inline uint8_t cleanBit(uint8_t id){return id>=1&&id<=3?uint8_t(1u<<(id-1)):0;}
inline bool validCleanMask(uint8_t m){return m>0&&m<=ALL_VIALS;}
inline uint8_t decodeDirty(uint32_t stored){
    // Versioned byte payload plus complement. Unknown/corrupt => all dirty.
    uint8_t m=uint8_t(stored&0xff);
    return m<=ALL_VIALS&&stored==(0x43510000u|(uint32_t(uint8_t(~m))<<8)|m)?m:ALL_VIALS;
}
inline uint32_t encodeDirty(uint8_t m){return 0x43510000u|(uint32_t(uint8_t(~m))<<8)|m;}
struct CleanProfile{
    // The station measures fillMs for 10 mL per branch. SOURCE_MS is unused.
    uint32_t sourceMs=0,fillMs=0,settleMs=0,drainMs=0,totalMs=0,cycles=0;
    bool valid()const{
        return sourceMs<=MAX_PULSE_MS&&fillMs>0&&fillMs<MAX_PULSE_MS
            &&settleMs==CLEAN_SOAK_MS&&drainMs>0&&drainMs<=MAX_PULSE_MS-fillMs
            &&totalMs>0&&totalMs<=MAX_PULSE_MS&&cycles==CLEAN_PASSES;
    }
};
enum class CleanStep:uint8_t{Idle,Route,InitialDrain,InitialTotal,Fill,Settle,Drain,Total,Verify,Complete,Fault};
inline const char* cleanStepName(CleanStep s){
    switch(s){
    case CleanStep::Idle:return "idle";case CleanStep::Route:return "route";
    case CleanStep::InitialDrain:return "initial_drain";case CleanStep::InitialTotal:return "initial_total";
    case CleanStep::Fill:return "fill";case CleanStep::Settle:return "settle";
    case CleanStep::Drain:return "drain";case CleanStep::Total:return "total";
    case CleanStep::Verify:return "verify";case CleanStep::Complete:return "complete";case CleanStep::Fault:return "fault";
    }return "unknown";
}
struct CleanPlan{
    CleanStep step=CleanStep::Idle;
    CleanProfile profiles[3];
    uint8_t mask=0,verified=0,owner=0,cycle=0;
    uint32_t since=0,stepAt=0;
    bool active()const{return step!=CleanStep::Idle&&step!=CleanStep::Complete&&step!=CleanStep::Fault;}
    void move(CleanStep s,uint32_t now){step=s;stepAt=now;}
    // Both pumps feed all three vials. Only individual drain durations may differ.
    static bool compatible(uint8_t m,const CleanProfile (&p)[3]){
        if(m!=ALL_VIALS)return false;
        for(const auto& q:p){
            if(!q.valid()||q.fillMs!=p[0].fillMs||q.totalMs!=p[0].totalMs)return false;
        }
        return true;
    }
    bool start(uint8_t m,const CleanProfile (&p)[3],uint32_t now){
        if(step!=CleanStep::Idle||!compatible(m,p))return false;
        *this=CleanPlan{};mask=m;since=now;owner=1;
        for(uint8_t i=0;i<3;++i)profiles[i]=p[i];
        move(CleanStep::Route,now);return true;
    }
    const CleanProfile& profile()const{return profiles[owner-1];}
    bool flushing()const{return cycle==CLEAN_PASSES&&(step==CleanStep::Fill||step==CleanStep::Drain);}
    uint8_t channel()const{
        if(!cleanBit(owner))return 0;
        switch(step){
        case CleanStep::InitialDrain:return uint8_t(owner+2);
        case CleanStep::InitialTotal:case CleanStep::Total:return 7;
        case CleanStep::Fill:return RINSE_RELAY;
        default:return 0;
        }
    }
    uint32_t duration()const{
        if(!cleanBit(owner))return 0;
        switch(step){
        case CleanStep::InitialDrain:return profile().drainMs;
        case CleanStep::InitialTotal:case CleanStep::Total:return profile().totalMs;
        case CleanStep::Fill:case CleanStep::Drain:{
            if(cycle==1)return profile().fillMs;
            uint32_t longest=0;
            for(const auto& p:profiles)if(p.drainMs>longest)longest=p.drainMs;
            return profile().fillMs+longest;
        }
        default:return 0;
        }
    }
    bool expired(uint32_t now)const{
        return active()&&(elapsed(now,since,CLEAN_LIMIT_MS)
            ||((step==CleanStep::Route||step==CleanStep::Verify)&&elapsed(now,stepAt,CLEAN_WAIT_MS)));
    }
    bool route(uint8_t id,uint32_t now){
        if(step!=CleanStep::Route||id!=owner||expired(now))return false;
        move(CleanStep::InitialDrain,now);return true;
    }
    bool pulseDone(uint32_t now){
        if(expired(now))return false;
        switch(step){
        case CleanStep::InitialDrain:
            if(owner<3){++owner;move(step,now);}
            else{owner=1;move(CleanStep::InitialTotal,now);}
            return true;
        case CleanStep::InitialTotal:cycle=1;move(CleanStep::Fill,now);return true;
        case CleanStep::Fill:move(cycle==1?CleanStep::Settle:CleanStep::Total,now);return true;
        case CleanStep::Drain:move(CleanStep::Total,now);return true;
        case CleanStep::Total:move(CleanStep::Verify,now);return true;
        default:return false;
        }
    }
    bool settleDone(uint32_t now){
        if(step!=CleanStep::Settle||expired(now)||!elapsed(now,stepAt,profile().settleMs))return false;
        cycle=CLEAN_PASSES;move(CleanStep::Fill,now);return true;
    }
    bool verify(uint8_t id,uint32_t now){
        if(step!=CleanStep::Verify||id!=owner||expired(now))return false;
        verified|=cleanBit(id);
        if(owner<3){++owner;move(CleanStep::Verify,now);}
        else{owner=0;move(CleanStep::Complete,now);}
        return true;
    }
    void fault(uint32_t now){move(CleanStep::Fault,now);}
    bool reset(){if(active())return false;*this=CleanPlan{};return true;}
};
}
