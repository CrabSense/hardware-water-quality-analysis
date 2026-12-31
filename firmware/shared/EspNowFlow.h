#pragma once
#include "Integration.h"
#include "No2Recipe.h"
#include "DosingCalibration.h"
#if defined(WQ_USB_BENCH)
#include "DropCalibration.h"
#endif
namespace wq {
// Separate wire mode from the dry command experiment. Exact V4 allowlist.
inline bool flowRequest(const uint8_t* p,size_t n){
    if(n!=15||p[0]!=UNIT||p[1]!=16||word(p+2)!=16||word(p+4)!=3||p[6]!=6||!valid(p,n))return false;
    const uint16_t ch=word(p+9),v=word(p+11);
    if(ch==0||ch==CMD_ARM||ch==CMD_CAPTURE)return v==0;
    if(ch>=1&&ch<=7)return v>=CAL_MIN_MS&&v<=MAX_PULSE_MS;
    if(ch>PRIME_COMMAND_BASE&&ch<=PRIME_COMMAND_BASE+7)return v>=CAL_MIN_MS&&v<=MAX_PRIME_MS;
#if defined(WQ_USB_BENCH)
    if((ch>DROP_COMMAND_BASE&&ch<=DROP_COMMAND_BASE+7)||(ch>CHECK_DROP_BASE&&ch<=CHECK_DROP_BASE+7))return v>0;
#endif
    if((ch>VOLUME_COMMAND_BASE&&ch<=VOLUME_COMMAND_BASE+7)||(ch>CHECK_VOLUME_BASE&&ch<=CHECK_VOLUME_BASE+7))return v>0;
    return false;
}
struct FlowLease {
    bool seen=false,synced=false,estopped=false;
    uint8_t session[16]{};
    uint32_t last=0;
    void invalidate(){seen=false;synced=false;}
    bool tick(uint32_t now){if(seen&&elapsed(now,last,LINK_LEASE_MS)){invalidate();return true;}return false;}
    bool poll(const uint8_t* s,uint32_t now){
        const bool changed=tick(now)||!seen||memcmp(session,s,16);
        if(changed){synced=false;memcpy(session,s,16);}
        seen=true;last=now;return changed;
    }
    bool permit(const uint8_t* s,uint16_t ch,uint32_t now){
        tick(now);
        return seen&&!memcmp(session,s,16)&&(ch==0||(synced&&!estopped));
    }
    void stopAccepted(){synced=true;}
    void estop(){estopped=true;synced=false;}
    void clear(){estopped=false;synced=false;}
};
}
