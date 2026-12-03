#pragma once
#include "Integration.h"
namespace wq {
// Deliberately isolated from Outputs, physical GPIO, camera and calibration.
inline bool dryRequest(const uint8_t* p,size_t n){
    if(n!=15||p[0]!=UNIT||p[1]!=16||word(p+2)!=16||word(p+4)!=3||p[6]!=6||!valid(p,n))return false;
    const uint16_t ch=word(p+9),ms=word(p+11);
    return ((ch==0||ch==CMD_ARM)&&ms==0)||(ch>=1&&ch<=7&&ms&&ms<=MAX_PULSE_MS);
}
inline bool dryResponse(const uint8_t* p,size_t n){
    return (n==8&&p[0]==UNIT&&p[1]==16&&word(p+2)==16&&word(p+4)==3&&valid(p,n))||
           (n==5&&p[0]==UNIT&&p[1]==0x90&&p[2]==3&&valid(p,n));
}
enum class DryResult { Reject, Accepted, Duplicate };
struct DryRun {
    Gate simulated;
    Replay replay;
    bool seen=false,synced=false,estopped=false;
    uint8_t session[16]{};
    uint32_t lastPoll=0,arms=0,pulses=0,stops=0;
    void reset(){simulated.disarm();synced=false;replay=Replay{};}
    void emergencyStop(){reset();estopped=true;}
    void clearEmergency(){reset();estopped=false;} // local operator only
    void tick(uint32_t now){
        if(seen&&elapsed(now,lastPoll,LINK_LEASE_MS)){seen=false;reset();}
        simulated.tick(now);
    }
    void poll(const uint8_t* peerSession,uint32_t now){
        tick(now);
        if(!seen||memcmp(session,peerSession,16)){reset();memcpy(session,peerSession,16);}
        seen=true;lastPoll=now;
    }
    DryResult command(const uint8_t* p,size_t n,const uint8_t* peerSession,uint32_t now){
        tick(now);
        if(!dryRequest(p,n)||!seen||memcmp(session,peerSession,16))return DryResult::Reject;
        uint16_t s=word(p+7),ch=word(p+9),ms=word(p+11);
        if(synced&&replay.identical(s,ch,ms))return DryResult::Duplicate;
        // STOP is always safe, and explicitly synchronizes the next sequence.
        if(ch==0){simulated.disarm();synced=true;++stops;}
        else {
            if(estopped||!synced||!nextSequence(replay,s))return DryResult::Reject;
            if(ch==CMD_ARM){
                if(simulated.armed)return DryResult::Reject;
                simulated.arm(now);++arms;
            }else{
                if(!simulated.pulse(uint8_t(ch),ms,7,now))return DryResult::Reject;
                ++pulses;
            }
        }
        replay.save(s,ch,ms);return DryResult::Accepted;
    }
};
}
