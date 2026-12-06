#include "../firmware/shared/WifiRecoveryPolicy.h"
#include <cassert>
#include <initializer_list>
int main(){
    using wq::wifiCommandAllowedAfterLoss;
    assert(wifiCommandAllowedAfterLoss(false,"capture 123"));
    assert(wifiCommandAllowedAfterLoss(true,"inventory"));
    assert(wifiCommandAllowedAfterLoss(true,"status"));
    assert(wifiCommandAllowedAfterLoss(true,"gw hello 0123456789abcdef0123456789abcdef"));
    for(auto command: {"arm","pulse 1 100","capture 123","gw hello","gw hello 0123456789abcdef0123456789abcdeg","gw hello 0123456789abcdef0123456789abcdef extra","gw command","batch start manual 7","inventory extra"})
        assert(!wifiCommandAllowedAfterLoss(true,command));
}
