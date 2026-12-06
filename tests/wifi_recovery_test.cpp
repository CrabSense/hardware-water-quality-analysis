#include "../firmware/shared/WifiRecoveryPolicy.h"
#include <cassert>
#include <initializer_list>
int main(){
    using wq::wifiCommandAllowedAfterLoss;
    assert(wifiCommandAllowedAfterLoss(false,"capture 123"));
    assert(wifiCommandAllowedAfterLoss(true,"inventory"));
    assert(wifiCommandAllowedAfterLoss(true,"status"));
    for(auto command: {"arm","pulse 1 100","capture 123","gw hello","batch start manual 7","inventory extra"})
        assert(!wifiCommandAllowedAfterLoss(true,command));
}
