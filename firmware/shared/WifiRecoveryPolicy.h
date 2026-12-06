#pragma once
#include <cstring>
namespace wq {
// After a lost active session, only read-only diagnostics are accepted until physical reset.
inline bool wifiCommandAllowedAfterLoss(bool inspection,const char* command) {
    return !inspection || !std::strcmp(command,"inventory") || !std::strcmp(command,"status") ||
        !std::strcmp(command,"clean status") || !std::strcmp(command,"batch status");
}
}
