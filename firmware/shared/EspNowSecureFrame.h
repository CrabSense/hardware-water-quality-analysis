#pragma once
#ifndef WQ_FLOW_PHYSICAL
#define WQ_FLOW_PHYSICAL 0
#endif
#include "EspNowFrame.h"
#include "EspNowDryRun.h"
#include "EspNowFlow.h"
#include "SensorRadio.h"
#ifndef WQ_SENSOR_RADIO
#define WQ_SENSOR_RADIO 0
#endif
namespace wq {
constexpr uint32_t SECURE_MAGIC=0x57515033u;
constexpr uint32_t FLOW_SIM_MAGIC=0x57514631u, FLOW_PHYSICAL_MAGIC=0x57514632u;
inline uint32_t modeMagic(bool flow,bool physical){return WQ_SENSOR_RADIO?SENSOR_MAGIC:flow?(physical?FLOW_PHYSICAL_MAGIC:FLOW_SIM_MAGIC):SECURE_MAGIC;}
constexpr uint32_t CHALLENGE_MS=180;
enum SecureKind : uint8_t { HELLO=1, CHALLENGE=2, READ_REQUEST=3, READ_RESPONSE=4, DRY_REQUEST=5, DRY_RESPONSE=6 };
struct SecureFrame {
    uint32_t magic, sequence;
    uint8_t session[16], nonce[16];
    uint8_t kind, length, reserved[2], data[64], tag[32];
};
static_assert(sizeof(SecureFrame)==140 && offsetof(SecureFrame,tag)==108,"secure wire layout");
inline bool nonzero(const uint8_t* p,size_t n){
    uint8_t v=0;for(size_t i=0;i<n;++i)v|=p[i];return v!=0;
}
inline bool constantEqual(const uint8_t* a,const uint8_t* b,size_t n){
    uint8_t diff=0;for(size_t i=0;i<n;++i)diff|=a[i]^b[i];return diff==0;
}
inline bool secureReadRequest(const uint8_t* p,size_t n){return WQ_SENSOR_RADIO?sensorRequest(p,n):radioRequest(p,n) || (WQ_FLOW_PHYSICAL&&n==8&&p[0]==UNIT&&p[1]==3&&word(p+2)==0&&word(p+4)==10&&valid(p,n));}
inline bool secureReadResponse(const uint8_t* p,size_t n){return WQ_SENSOR_RADIO?sensorResponse(p,n):radioResponse(p,n) || (WQ_FLOW_PHYSICAL&&n==25&&p[0]==UNIT&&p[1]==3&&p[2]==20&&valid(p,n));}
inline bool secureShape(const SecureFrame& f,bool dry=false,bool flow=false,bool physical=false){
    if(WQ_SENSOR_RADIO&&(dry||flow||physical))return false;
    if(f.magic!=modeMagic(flow,physical)||!f.sequence||!nonzero(f.session,16)||f.reserved[0]||f.reserved[1]||f.length>64)return false;
    if(nonzero(f.data+f.length,64-f.length))return false;
    switch(f.kind){
    case HELLO:return !f.length&&!nonzero(f.nonce,16);
    case CHALLENGE:return !f.length&&nonzero(f.nonce,16);
    case READ_REQUEST:return nonzero(f.nonce,16)&&secureReadRequest(f.data,f.length);
    case READ_RESPONSE:return nonzero(f.nonce,16)&&secureReadResponse(f.data,f.length);
    case DRY_REQUEST:return nonzero(f.nonce,16)&&((flow&&flowRequest(f.data,f.length))||(!flow&&dry&&dryRequest(f.data,f.length)));
    case DRY_RESPONSE:return (dry||flow)&&nonzero(f.nonce,16)&&dryResponse(f.data,f.length);
    default:return false;
    }
}
inline bool sameTransaction(const SecureFrame& a,const SecureFrame& b){
    return a.sequence==b.sequence&&constantEqual(a.session,b.session,16);
}
inline bool sameChallenge(const SecureFrame& a,const SecureFrame& b){
    return sameTransaction(a,b)&&constantEqual(a.nonce,b.nonce,16);
}
// Only used AFTER authentication. Fresh nonce supplied by ESP hardware RNG.
struct ChallengeGate {
    SecureFrame challenge{};
    uint32_t issued=0;
    bool open=false;
    bool issue(const SecureFrame& hello,const uint8_t* nonce,uint32_t now,bool flow=false,bool physical=false){
        if(!secureShape(hello,false,flow,physical)||hello.kind!=HELLO||!nonzero(nonce,16))return false;
        challenge=hello;challenge.kind=CHALLENGE;
        memcpy(challenge.nonce,nonce,16);memset(challenge.tag,0,32);
        issued=now;open=true;return true;
    }
    bool consume(const SecureFrame& req,uint32_t now,bool dry=false,bool flow=false,bool physical=false){
        if(!open)return false;
        if(elapsed(now,issued,CHALLENGE_MS)){open=false;return false;}
        if(!secureShape(req,dry,flow,physical)||(req.kind!=READ_REQUEST&&!((dry||flow)&&req.kind==DRY_REQUEST))||!sameChallenge(challenge,req))return false;
        open=false;return true;
    }
};
}
