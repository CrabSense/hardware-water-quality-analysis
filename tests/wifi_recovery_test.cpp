#include "../firmware/shared/WifiRecoveryPolicy.h"
#include <cassert>
#include <initializer_list>
int main(){
    using wq::wifiCommandAllowedAfterLoss;
    assert(wifiCommandAllowedAfterLoss(false,"capture 123"));
    assert(wifiCommandAllowedAfterLoss(true,"inventory"));
    assert(wifiCommandAllowedAfterLoss(true,"status"));
    assert(wifiCommandAllowedAfterLoss(true,"gw hello 0123456789abcdef0123456789abcdef"));
    assert(wifiCommandAllowedAfterLoss(true,"capture 60000",true));
    assert(wifiCommandAllowedAfterLoss(true,"capture 65535",true));
    assert(!wifiCommandAllowedAfterLoss(true,"capture 60000"));
    for(auto command: {"capture 59999","capture 65536","capture 60000 extra","capture +60000","arm","pulse 1 100"})
        assert(!wifiCommandAllowedAfterLoss(true,command,true));
    for(auto command: {"arm","pulse 1 100","capture 123","gw hello","gw hello 0123456789abcdef0123456789abcdeg","gw hello 0123456789abcdef0123456789abcdef extra","gw command","batch start manual 7","inventory extra"})
        assert(!wifiCommandAllowedAfterLoss(true,command));
}
