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
inline bool wifiCommissioningCapture(const char* command) {
    if(std::strlen(command)!=13 || std::strncmp(command,"capture ",8)) return false;
    unsigned id=0;
    for(unsigned i=8;i<13;++i){
        if(command[i]<'0'||command[i]>'9') return false;
        id=id*10+unsigned(command[i]-'0');
    }
    return id>=60000 && id<=65535;
}
inline bool wifiCommandAllowedAfterLoss(bool inspection,const char* command,bool slaveCommissioning=false) {
    return !inspection || (slaveCommissioning && wifiCommissioningCapture(command)) || wifiInspectionHello(command) || !std::strcmp(command,"inventory") || !std::strcmp(command,"status") ||
        !std::strcmp(command,"clean status") || !std::strcmp(command,"batch status");
}
}
