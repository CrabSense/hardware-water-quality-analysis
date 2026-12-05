#include "../firmware/shared/EspNowSecureFrame.h"
#include <cassert>
using namespace wq;
int main(){
    SensorRaw s{};s.boot=42;uint8_t b[29]{};
    assert(sensorReply(b,s,0)==29&&sensorResponse(b,29)&&word(b+13)==SENSOR_INVALID);
    s.sequence=1;s.sampledAt=UINT32_MAX-100;s.phMv=1385;s.tdsMv=54;s.rtd=27600;s.fault=0;
    sensorReply(b,s,100);assert(sensorResponse(b,29)&&word(b+13)==201&&word(b+15)==1385);
    SecureFrame f{};f.magic=SENSOR_MAGIC;f.sequence=1;f.session[0]=1;f.nonce[0]=2;f.kind=READ_RESPONSE;f.length=29;memcpy(f.data,b,29);
    assert(secureShape(f));assert(!secureShape(f,false,true,false));f.magic=SECURE_MAGIC;assert(!secureShape(f));
    sensorReply(b,s,3000);assert(sensorResponse(b,29)&&word(b+15)==SENSOR_INVALID);
    put(b+15,1);seal(b,27);assert(!sensorResponse(b,29));
    uint8_t req[8]={UNIT,3,0,0,0,12};seal(req,6);assert(secureReadRequest(req,8)&&!radioRequest(req,8));
    req[5]=8;seal(req,6);assert(!secureReadRequest(req,8)&&radioRequest(req,8));
}
