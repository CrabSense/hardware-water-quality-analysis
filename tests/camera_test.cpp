#include "../firmware/shared/Jpeg.h"
#include <cassert>
#include "../firmware/shared/CameraWarmup.h"
int main(){
    wq::CameraWarmup warm;warm.reset(100);
    for(unsigned i=0;i<40;++i)assert(!warm.accept(100+i*50));
    assert(!warm.accept(3099));assert(warm.accept(3100));
    warm.reset(0xfffffff0u);for(unsigned i=0;i<40;++i)assert(!warm.accept(0xfffffff0u+i));
    assert(warm.accept(0xfffffff0u+3000u));
    warm.reset(0);assert(!warm.accept(4000));
    const uint8_t jpeg[]={0xff,0xd8,0x00,0xff,0xd9};
    assert(wq::jpegEnvelope(jpeg,sizeof(jpeg)));
    assert(!wq::jpegEnvelope(jpeg,3));assert(!wq::jpegEnvelope(nullptr,5));
    assert(!wq::jpegEnvelope(jpeg,wq::CAMERA_MAX_BYTES+1));
    const uint8_t digits[]={'1','2','3','4','5','6','7','8','9'};
    assert(wq::jpegCrc(digits,9)==0xcbf43926u);
}
