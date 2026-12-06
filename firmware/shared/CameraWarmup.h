#pragma once
#include <stdint.h>
namespace wq {
struct CameraWarmup {
    uint32_t since=0, skipped=0;
    void reset(uint32_t now){since=now;skipped=0;}
    bool accept(uint32_t now){
        if(uint32_t(now-since)<3000u || skipped<40u){++skipped;return false;}
        return true;
    }
};
}
