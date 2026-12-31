#include "../firmware/shared/CleanPlan.h"
#include <cassert>
using namespace wq;
int main(){
    for(uint8_t i=0;i<=7;++i)assert(decodeDirty(encodeDirty(i))==i);
    assert(decodeDirty(UINT32_MAX)==7);assert(decodeDirty(encodeDirty(0)^0x100)==7);
    assert(decodeDirty(encodeDirty(8))==7);
    CleanProfile p[3];CleanPlan c;assert(!c.start(0,p,0));assert(!c.start(8,p,0));assert(!c.start(1,p,0));
    for(auto& q:p){q.sourceMs=100;q.fillMs=200;q.settleMs=60000;q.drainMs=300;q.totalMs=400;q.cycles=2;}
    p[0].sourceMs=0; // Legacy source values never add another pulse.
    p[1].drainMs=301;p[2].drainMs=302;
    for(uint8_t m=1;m<7;m++)assert(!c.start(m,p,0));
    ++p[1].fillMs;assert(!c.start(7,p,0));--p[1].fillMs;
    ++p[1].settleMs;assert(!c.start(7,p,0));--p[1].settleMs;
    ++p[2].totalMs;assert(!c.start(7,p,0));--p[2].totalMs;
    ++p[2].cycles;assert(!c.start(7,p,0));--p[2].cycles;
    assert(c.start(7,p,0));assert(c.owner==1&&c.step==CleanStep::Route&&!c.channel());
    assert(!c.route(3,1));assert(c.route(1,1));
    uint32_t t=1;
    auto drains=[&](){
        for(unsigned ch=3;ch<=5;ch++){
            assert(c.channel()==ch&&c.duration()==300+ch-3);
            assert(c.pulseDone(++t));
        }
        assert(c.channel()==7&&c.duration()==400);assert(c.pulseDone(++t));
    };
    drains();
    assert(c.cycle==1&&c.channel()==6&&c.duration()==200&&!c.flushing());
    assert(c.pulseDone(++t));assert(!c.channel());
    assert(!c.settleDone(t+59999));t+=60000;assert(c.settleDone(t));
    assert(c.cycle==2&&c.channel()==6&&c.duration()==502&&c.flushing());
    assert(c.pulseDone(++t));assert(c.channel()==7&&c.duration()==400);
    assert(c.pulseDone(++t));
    for(uint8_t id=1;id<=3;id++){
        assert(c.step==CleanStep::Verify&&!c.channel()&&c.owner==id);
        assert(!c.verify(id==3?1:3,t));assert(c.verify(id,++t));
    }
    assert(c.step==CleanStep::Complete&&c.verified==7&&!c.active());assert(c.reset());
    assert(c.start(7,p,0));assert(!c.route(1,CLEAN_WAIT_MS));assert(c.expired(CLEAN_WAIT_MS));
    assert(!c.reset());c.fault(CLEAN_WAIT_MS);assert(c.reset());
    p[1].cycles=6;assert(!c.start(7,p,0));p[1].cycles=2;
    p[1].fillMs=UINT32_MAX;assert(!c.start(7,p,0));p[1].fillMs=200;
    assert(c.start(7,p,UINT32_MAX-100));assert(c.route(1,0));assert(c.channel()==3);assert(!c.expired(0));
    c.fault(1);assert(!c.verify(1,2));assert(c.verified==0);assert(c.reset());
    for(auto& q:p)q.settleMs=59999;
    assert(!c.start(7,p,0));
    for(auto& q:p){q.settleMs=60000;q.cycles=1;}
    assert(!c.start(7,p,0));
    for(auto& q:p){q.cycles=2;q.fillMs=9700;}
    assert(!c.start(7,p,0)); // Y4 and Y5 would exceed the valve pulse limit.

    Gate g;const uint32_t start=UINT32_MAX-400;
    assert(!g.rinse(500,300,300,300,start));
    g.arm(start);
    assert(!g.rinse(500,0,300,300,start)&&!g.rinse(9800,300,300,300,start));
    assert(!g.rinse(UINT32_MAX,1,1,1,start));
    assert(g.rinse(500,400,200,300,start));
    assert(g.outputMask()==0x3c&&!g.pulse(7,500,8,start));
    g.tick(start+500u);assert(g.outputMask()==0x1c);
    g.tick(start+700u);assert(g.outputMask()==0x14);
    g.tick(start+800u);assert(g.outputMask()==0x04);
    g.tick(start+900u);assert(!g.outputMask());
    assert(g.pulse(6,500,8,start+901u)&&g.outputMask()==0x20);
    g.disarm();assert(!g.outputMask());
}
