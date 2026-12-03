#include "../firmware/shared/EspNowFrame.h"
#include <cassert>
using namespace wq;
int main(){
    RadioFrame f{};f.magic=RADIO_MAGIC;f.session=7;f.sequence=9;f.kind=RADIO_REQUEST;
    uint8_t req[8]={UNIT,3,0,0,0,8};seal(req,6);
    memcpy(f.data,req,8);f.length=8;
    assert(radioValid(f,RADIO_REQUEST));assert(!radioValid(f,RADIO_RESPONSE));
    f.data[1]=16;seal(f.data,6);assert(!radioValid(f,RADIO_REQUEST));
    memcpy(f.data,req,8);f.length=255;assert(!radioValid(f,RADIO_REQUEST));
    f.length=8;f.data[7]^=1;assert(!radioValid(f,RADIO_REQUEST));
    memcpy(f.data,req,8);f.reserved[0]=1;assert(!radioValid(f,RADIO_REQUEST));
    f.reserved[0]=0;f.session=0;assert(!radioValid(f,RADIO_REQUEST));
    f.session=7;f.kind=RADIO_RESPONSE;f.length=21;
    memset(f.data,0,sizeof(f.data));f.data[0]=UNIT;f.data[1]=3;f.data[2]=16;seal(f.data,19);
    assert(radioMatches(f,7,9));assert(!radioMatches(f,8,9));assert(!radioMatches(f,7,10));
    f.data[5]^=1;assert(!radioMatches(f,7,9));
}
