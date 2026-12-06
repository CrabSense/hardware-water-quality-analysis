#include "../firmware/shared/EspNowSecureFrame.h"
#include <cassert>
using namespace wq;
int main(){
    uint8_t p[15]={UNIT,16,0,16,0,3,6};
    auto req=[&](uint16_t ch,uint16_t v){put(p+7,1);put(p+9,ch);put(p+11,v);seal(p,13);return flowRequest(p,15);};
    assert(req(0,0)&&req(CMD_ARM,0)&&req(CMD_CAPTURE,0));
    assert(req(7,250)&&req(VOLUME_COMMAND_BASE+7,200)&&req(CHECK_VOLUME_BASE+1,100));
    assert(!req(8,250)&&!req(1,249)&&!req(CMD_CAPTURE,1)&&!req(VOLUME_COMMAND_BASE+8,200));
    assert(req(PRIME_COMMAND_BASE+1,60000)&&req(PRIME_COMMAND_BASE+7,250));
    assert(!req(PRIME_COMMAND_BASE+1,60001)&&!req(PRIME_COMMAND_BASE+8,60000)&&!req(PRIME_COMMAND_BASE+1,249));
    assert(!req(1,60000));
    Gate pump;pump.arm(0);assert(pump.prime(1,60000,1));pump.tick(30001);assert(pump.channel==1);pump.tick(60001);assert(!pump.channel&&!pump.armed);
    assert(req(VOLUME_COMMAND_BASE+1,100));
    SecureFrame hello{};hello.magic=FLOW_SIM_MAGIC;hello.sequence=1;hello.session[0]=1;hello.kind=HELLO;
    uint8_t a[16]={1},b[16]={2};
    ChallengeGate g;
    assert(!secureShape(hello));assert(!secureShape(hello,false,true,true));
    assert(g.issue(hello,b,0,true,false));
    auto f=g.challenge;f.kind=DRY_REQUEST;f.length=15;memcpy(f.data,p,15);
    assert(!secureShape(f,true));assert(secureShape(f,false,true,false));
    assert(g.consume(f,1,false,true,false));assert(!g.consume(f,2,false,true,false));
    FlowLease l;assert(!l.permit(a,0,0));assert(l.poll(a,0));
    assert(!l.permit(a,CMD_ARM,1)&&l.permit(a,0,1));l.stopAccepted();
    assert(l.permit(a,CMD_ARM,2));assert(l.tick(1500));assert(!l.synced);
    assert(l.poll(a,1501));assert(!l.permit(a,1,1502));l.stopAccepted();
    assert(l.poll(b,1503));assert(!l.permit(a,0,1504));l.stopAccepted();
    l.estop();assert(l.permit(b,0,1505));l.stopAccepted();assert(!l.permit(b,CMD_ARM,1506));
    l.clear();assert(!l.permit(b,CMD_ARM,1507));l.stopAccepted();assert(l.permit(b,CMD_ARM,1508));
}
