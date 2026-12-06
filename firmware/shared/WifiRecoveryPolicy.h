#pragma once
#include <cstring>
namespace wq {
inline bool wifiInspectionHello(const char* command) {
    if(std::strlen(command)!=41 || std::strncmp(command,"gw hello ",9)) return false;
    for(unsigned i=9;i<41;++i) {
        const char c=command[i];
        if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F'))) return false;
    }
    return true;
}
// Read-only handshake does not clear inspection or authorize actuation.
inline bool wifiCommandAllowedAfterLoss(bool inspection,const char* command) {
    return !inspection || wifiInspectionHello(command) || !std::strcmp(command,"inventory") || !std::strcmp(command,"status") ||
        !std::strcmp(command,"clean status") || !std::strcmp(command,"batch status");
}
}
