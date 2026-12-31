#pragma once
#include <stdint.h>
#include <stdio.h>

namespace wq {
// Give association and DHCP time to finish. Never restart a healthy station
// because the time server or the Kiosk is unavailable.
struct SlaveWifiRecovery {
    uint32_t attempts=0;
    bool due(uint32_t now, bool hasAddress) {
        if (hasAddress) {
            waiting=false;
            delayMs=10000;
            return false;
        }
        if (!waiting) {
            waiting=true;
            since=now;
            return false;
        }
        if (uint32_t(now-since)<delayMs) return false;
        since=now;
        delayMs=delayMs>=30000 ? 60000 : delayMs*2;
        ++attempts;
        return true;
    }
private:
    bool waiting=false;
    uint32_t since=0, delayMs=10000;
};

inline bool formatSlaveWifi(char (&out)[112], uint64_t peer, unsigned reset,
                            uint32_t uptime, int rssi, unsigned reason,
                            uint32_t retries, uint32_t lostIp) {
    const int n=snprintf(out,sizeof(out),"WB WIFI 1 %012llx %u %lu %d %u %lu %lu\n",
        (unsigned long long)(peer & 0xffffffffffffULL),reset,(unsigned long)uptime,
        rssi,reason,(unsigned long)retries,(unsigned long)lostIp);
    return n>0 && n<int(sizeof(out));
}
}
