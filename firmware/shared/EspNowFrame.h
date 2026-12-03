#pragma once
#include "Bench.h"

namespace wq {
constexpr uint32_t RADIO_MAGIC=0x57515032u;
constexpr uint8_t RADIO_REQUEST=1, RADIO_RESPONSE=2;
struct RadioFrame {
    uint32_t magic, session, sequence;
    uint8_t kind, length, reserved[2], data[64];
};
static_assert(sizeof(RadioFrame)==80,"radio frame size");
inline bool radioRequest(const uint8_t* p,size_t n){
    return n==8&&p[0]==UNIT&&p[1]==3&&word(p+2)==0&&word(p+4)==8&&valid(p,n);
}
inline bool radioResponse(const uint8_t* p,size_t n){
    return n==21&&p[0]==UNIT&&p[1]==3&&p[2]==16&&valid(p,n);
}
inline bool radioValid(const RadioFrame& f,uint8_t kind){
    if(f.magic!=RADIO_MAGIC||!f.session||!f.sequence||f.kind!=kind||f.reserved[0]||f.reserved[1])return false;
    if(kind==RADIO_REQUEST)return radioRequest(f.data,f.length);
    if(kind==RADIO_RESPONSE)return radioResponse(f.data,f.length);
    return false;
}
inline bool radioMatches(const RadioFrame& f,uint32_t session,uint32_t seq){
    return radioValid(f,RADIO_RESPONSE)&&f.session==session&&f.sequence==seq;
}
}
