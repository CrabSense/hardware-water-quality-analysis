#include "../firmware/shared/GpioBench.h"
#include <cassert>
using namespace wq;
int main(){
    GpioBench locked(true,false);assert(!locked.arm(0));assert(!locked.pulse(1,250,0));
    GpioBench m(true,true);assert(!m.pulse(1,250,0));assert(m.arm(1));
    assert(!m.pulse(6,250,2));assert(!m.pulse(0,250,2));assert(!m.pulse(1,249,2));
    assert(m.pulse(1,250,2));assert(!m.pulse(2,250,3));m.tick(251);assert(m.channel==1);
    m.tick(252);assert(!m.channel&&!m.armed);assert(!m.pulse(1,250,253));
    assert(m.arm(300));assert(m.pulse(8,10000,301));m.stop();assert(!m.channel&&!m.armed);
    GpioBench s(false,true);assert(s.arm(0xfffffff0u));assert(!s.pulse(8,250,0xfffffff1u));
    assert(s.pulse(7,250,0xfffffff1u));s.tick(0xebu);assert(!s.channel&&!s.armed);
    assert(s.arm(1000));s.tick(31000);assert(!s.armed);
}
