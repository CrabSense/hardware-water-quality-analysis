#pragma once
// Host-only peripherals. Runtime dispatch/fault/STOP functions are extracted
// unchanged from each firmware main.cpp by test_firmware_dispatch.py.
#include "firmware/shared/Bench.h"
#include "firmware/shared/CleanPlan.h"
#include "firmware/shared/BatchPlan.h"
#include "firmware/shared/No2Recipe.h"
#include "firmware/shared/No3Recipe.h"
#include "firmware/shared/Nh3Recipe.h"
#include "firmware/shared/AssayOwnership.h"
#include "firmware/shared/SampleEvidence.h"
#include "firmware/shared/EspNowFlow.h"
#include "firmware/shared/GatewayProtocol.h"
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <deque>
#include <iostream>
#include <string>
#include <vector>
using namespace wq;
using std::isfinite;

#define WQ_PRODUCTION_CANDIDATE 1
#define WQ_FLOW_PHYSICAL 1
#define WQ_WIFI_TRANSPORT 1
#define WQ_ESPNOW_FLOW 1
#define WQ_ESPNOW_DRYRUN 0
#define WQ_FLOW_SIMULATED 0
#define WQ_ENABLE_CAL_PULSE 1
#define WQ_CONTROL_AVAILABLE 1
#define WQ_COMMAND_LINK 1
#define WQ_LINK_ENABLED 1
#define WQ_ENABLE_CLEAN_SUPERVISED 1
#define WQ_WIFI_SENSOR_RAW 0
#define WQ_SLAVE_SENSOR_CHECK 0
#define WQ_ENABLE_PT100 0
#define WQ_PT100_RREF 430.0f

uint32_t testNow=1000;
uint32_t millis(){return testNow;}
void delay(uint32_t ms){testNow+=ms;}
struct TestLine {
    std::deque<std::string> pending;
    std::string current;
    const char* read(){
        if(pending.empty())return nullptr;
        current=pending.front();pending.pop_front();return current.c_str();
    }
} cli;
struct TestConsole {
    struct Record{std::string text;bool local;};
    struct Observation {uint32_t at;uint8_t channel;bool linked;uint8_t vial,relayMask;};
    Observation twin{};
    void observeTwin(uint32_t at,uint8_t channel,bool linked,uint8_t vial,uint8_t mask=0){
        twin={at,channel,linked,vial,mask};
    }
    bool serviceReply=false;
    uint32_t generation=1;
    TestLine service;
    std::vector<Record> records;
    const char* serviceLine(){return service.read();}
    uint32_t sessionGeneration(){return generation;}
    void println(const char* s){records.push_back({std::string(s)+"\n",serviceReply});}
    void print(const char* s){records.push_back({s,serviceReply});}
    void printf(const char* format,...){
        char buffer[2048];va_list args;va_start(args,format);
        vsnprintf(buffer,sizeof(buffer),format,args);va_end(args);
        records.push_back({buffer,serviceReply});
    }
    bool contains(const std::string& needle,bool local=false)const{
        for(const auto& r:records)if(r.local==local&&r.text.find(needle)!=std::string::npos)return true;
        return false;
    }
} benchConsole,Serial;
struct TestOutputs {
    Gate gate;
    int stops=0,pulses=0,arms=0;
    void stop(){++stops;gate.disarm();}
    void tick(uint32_t now){gate.tick(now);}
    bool arm(uint32_t now){++arms;gate.arm(now);return true;}
    bool pulse(uint8_t ch,uint16_t ms,uint8_t limit,uint32_t now){++pulses;return gate.pulse(ch,ms,limit,now);}
    bool rinse(uint32_t fill,uint32_t y3,uint32_t y4,uint32_t y5,uint32_t now){
        ++pulses;return gate.rinse(fill,y3,y4,y5,now);
    }
    bool prime(uint8_t ch,uint16_t ms,uint32_t now){++pulses;return gate.prime(ch,ms,now);}
} outputs;
void benchWatchdogTick(TestOutputs*){}
void inventory(bool,bool){}
void require(bool value,const char* message){if(!value){std::cerr<<message<<'\n';std::exit(1);}}
