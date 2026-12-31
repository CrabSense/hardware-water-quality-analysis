#include <cassert>
#include <cstdint>
#include <cstring>
#include "../firmware/esp32-slave/SlaveWifiRecovery.h"

int main() {
    wq::SlaveWifiRecovery s;
    // Even when the initial begin() fails without a disconnect event.
    assert(!s.due(100, false));
    assert(!s.due(10099, false));
    assert(s.due(10100, false));
    assert(!s.due(30099, false));
    assert(s.due(30100, false));
    assert(s.due(70100, false));
    assert(!s.due(130099, false));
    assert(s.due(130100, false));
    assert(s.due(190100, false));
    // Returning with an IP cancels retries, loss of IP starts a new grace period.
    assert(!s.due(190200, true));
    assert(!s.due(300000, true));
    assert(!s.due(300001, false));
    assert(!s.due(310000, false));
    assert(s.due(310001, false));
    assert(s.attempts == 6);
    assert(!s.due(310002, true));
    assert(!s.due(310003, false));
    assert(!s.due(315000, true));
    assert(!s.due(325000, true));
    wq::SlaveWifiRecovery wrap;
    assert(!wrap.due(UINT32_MAX-4999, false));
    assert(!wrap.due(4999, false));
    assert(wrap.due(5000, false));
    char line[112];
    assert(wq::formatSlaveWifi(line,0x222222222222ULL,9,123,-65,201,3,1));
    assert(std::strcmp(line,"WB WIFI 1 222222222222 9 123 -65 201 3 1\n")==0);
    assert(wq::formatSlaveWifi(line,0x000000000123ULL,0,UINT32_MAX,-127,255,UINT32_MAX,UINT32_MAX));
    assert(std::strcmp(line,"WB WIFI 1 000000000123 0 4294967295 -127 255 4294967295 4294967295\n")==0);
}
