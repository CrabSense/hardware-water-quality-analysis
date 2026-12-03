#include "../firmware/shared/EspNowSecureFrame.h"
#include <cassert>
using namespace wq;
int main(){
    SecureFrame hello{};hello.magic=SECURE_MAGIC;hello.sequence=1;hello.kind=HELLO;hello.session[0]=1;
    assert(secureShape(hello));
    uint8_t a[16]={1},b[16]={2};
    ChallengeGate g;
    assert(g.issue(hello,a,100));
    auto req=g.challenge;req.kind=READ_REQUEST;req.length=8;
    uint8_t poll[8]={UNIT,3,0,0,0,8};seal(poll,6);memcpy(req.data,poll,8);
    assert(secureShape(req));assert(g.consume(req,101));assert(!g.consume(req,102));
    // Replay old HELLO after a reboot: a new challenge never accepts old request.
    ChallengeGate rebooted;assert(rebooted.issue(hello,b,105));assert(!rebooted.consume(req,106));
    auto fresh=req;memcpy(fresh.nonce,b,16);
    assert(!rebooted.consume(fresh,285));assert(!rebooted.consume(fresh,286));
    assert(g.issue(hello,b,300));
    fresh.data[1]=16;seal(fresh.data,6);assert(!secureShape(fresh));assert(!g.consume(fresh,301));
    memcpy(fresh.data,poll,8);fresh.data[63]=1;assert(!secureShape(fresh));fresh.data[63]=0;
    fresh.sequence=2;assert(!g.consume(fresh,301));fresh.sequence=1;
    fresh.session[0]=2;assert(!g.consume(fresh,301));fresh.session[0]=1;
    assert(g.consume(fresh,301));
    auto response=fresh;response.kind=READ_RESPONSE;response.length=21;memset(response.data,0,64);
    response.data[0]=UNIT;response.data[1]=3;response.data[2]=16;seal(response.data,19);
    assert(secureShape(response)&&sameChallenge(fresh,response));response.nonce[0]^=1;
    assert(!sameChallenge(fresh,response));response.length=255;assert(!secureShape(response));
    assert(constantEqual(a,a,16)&&!constantEqual(a,b,16));
}
