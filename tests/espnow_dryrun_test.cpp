#include "../firmware/shared/EspNowSecureFrame.h"
#include <cassert>
using namespace wq;
void req(uint8_t* p,uint16_t s,uint16_t ch,uint16_t ms){
    const uint8_t head[]={UNIT,16,0,16,0,3,6};memcpy(p,head,7);
    put(p+7,s);put(p+9,ch);put(p+11,ms);seal(p,13);
}
int main(){
    DryRun d;uint8_t a[16]={1},b[16]={2},p[15];
    req(p,1,0,0);assert(d.command(p,15,a,0)==DryResult::Reject);
    d.poll(a,1);assert(d.command(p,15,a,2)==DryResult::Accepted);
    assert(d.command(p,15,a,3)==DryResult::Duplicate&&d.stops==1);
    req(p,2,1,500);assert(d.command(p,15,a,4)==DryResult::Reject);
    req(p,2,CMD_ARM,0);assert(d.command(p,15,a,5)==DryResult::Accepted);
    assert(d.command(p,15,a,6)==DryResult::Duplicate&&d.arms==1);
    req(p,3,1,500);assert(d.command(p,15,a,7)==DryResult::Accepted);
    assert(d.command(p,15,a,8)==DryResult::Duplicate&&d.pulses==1&&d.simulated.started==7);
    req(p,3,2,500);assert(d.command(p,15,a,9)==DryResult::Reject);
    req(p,4,2,500);assert(d.command(p,15,a,10)==DryResult::Reject);
    d.tick(507);assert(d.simulated.channel==0);
    req(p,4,2,500);assert(d.command(p,15,a,508)==DryResult::Accepted);
    d.poll(a,600);d.tick(2100);assert(!d.synced&&!d.simulated.armed&&!d.simulated.channel);
    d.poll(b,2101);assert(d.command(p,15,a,2102)==DryResult::Reject);
    req(p,5,CMD_ARM,0);assert(d.command(p,15,b,2103)==DryResult::Reject);
    req(p,1,0,0);assert(d.command(p,15,b,2104)==DryResult::Accepted);
    req(p,2,CMD_ARM,0);assert(d.command(p,15,b,2105)==DryResult::Accepted);
    d.poll(a,2106);assert(!d.simulated.armed&&!d.synced);
    // Expire the link with a pulse still active, then require explicit STOP.
    DryRun loss;
    loss.poll(a,0);req(p,1,0,0);assert(loss.command(p,15,a,1)==DryResult::Accepted);
    req(p,2,CMD_ARM,0);assert(loss.command(p,15,a,2)==DryResult::Accepted);
    req(p,3,1,10000);assert(loss.command(p,15,a,3)==DryResult::Accepted);
    loss.tick(1499);assert(loss.simulated.channel==1);
    loss.tick(1500);assert(!loss.simulated.channel&&!loss.simulated.armed&&!loss.synced);
    loss.poll(a,1501);assert(!loss.synced&&loss.pulses==1);
    req(p,4,CMD_ARM,0);assert(loss.command(p,15,a,1502)==DryResult::Reject);
    req(p,5,0,0);assert(loss.command(p,15,a,1503)==DryResult::Accepted);
    req(p,6,CMD_ARM,0);assert(loss.command(p,15,a,1504)==DryResult::Accepted);
    req(p,7,2,10000);assert(loss.command(p,15,a,1505)==DryResult::Accepted);
    loss.emergencyStop();assert(loss.estopped&&!loss.simulated.channel&&!loss.synced);
    loss.poll(b,1506);assert(loss.estopped);
    req(p,8,0,0);assert(loss.command(p,15,b,1507)==DryResult::Accepted);
    req(p,9,CMD_ARM,0);assert(loss.command(p,15,b,1508)==DryResult::Reject);
    loss.clearEmergency();assert(!loss.estopped&&!loss.synced);
    assert(loss.command(p,15,b,1509)==DryResult::Reject);
    req(p,10,0,0);assert(loss.command(p,15,b,1510)==DryResult::Accepted);
    req(p,11,CMD_ARM,0);assert(loss.command(p,15,b,1511)==DryResult::Accepted);
    SecureFrame hello{};hello.magic=SECURE_MAGIC;hello.sequence=1;hello.session[0]=1;hello.kind=HELLO;
    ChallengeGate gate;assert(gate.issue(hello,b,0));
    auto f=gate.challenge;f.kind=DRY_REQUEST;f.length=15;memcpy(f.data,p,15);
    assert(!secureShape(f));assert(secureShape(f,true));
    assert(!gate.consume(f,1));assert(gate.consume(f,1,true));assert(!gate.consume(f,2,true));
    req(p,2,CMD_CAPTURE,0);assert(!dryRequest(p,15));
    req(p,2,1,10001);assert(!dryRequest(p,15));
    req(p,2,8,100);assert(!dryRequest(p,15));
    uint8_t exc[5]={UNIT,0x90,3};seal(exc,3);assert(dryResponse(exc,5));
}
