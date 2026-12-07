#include "tests/firmware_dispatch_common.h"

No2Recipe no2;No2Profile no2Profile;bool no2Issued=false;
No3Recipe no3;No3Profile no3Profile;bool no3Issued=false;
Nh3Recipe nh3;Nh3Profile nh3Profile;bool nh3Issued=false;
BatchPlan batch;char batchId[17]={};uint8_t routePrompt=0;bool batchOptical=false;
uint32_t routeAt=0,batchTotalAt=0,batchTotalMs=1000;bool batchTotalIssued=false;
CleanPlan cleaning;CleanProfile cleanProfiles[3];bool cleanIssued=false,gwAccepted=false;
GatewaySequence gwSequence;char gwBoot[17]="0123456789abcdef";
struct TestDirty {
    uint8_t dirty=7;
    bool healthy(){return true;}bool clean(){return dirty==0;}uint8_t mask(){return dirty;}
    bool mark(uint8_t m){dirty|=m;return true;}bool verified(uint8_t m){dirty&=uint8_t(~m);return true;}
} dirtyStore;
bool linked=true,flowSynced=true;uint32_t lastGood=1000,lastPoll=1000,lastSample=1000;
uint16_t remoteState=0,remoteChannel=0,calMask=0x7f,seq=0;
int remoteStops=0,otherRemoteCommands=0,polls=0,recipeTicks=0,networkCommands=0;
bool command(uint16_t ch,uint16_t){if(ch==0)++remoteStops;else ++otherRemoteCommands;return true;}
bool poll(){++polls;lastGood=millis();return true;}
bool flowReady(){return flowSynced&&linked;}
bool masterArm(uint32_t now){return outputs.arm(now);}
bool masterPulse(uint8_t ch,uint16_t ms,uint8_t limit,uint32_t now){return outputs.pulse(ch,ms,limit,now);}
struct TestBus{void invalidateSession(){}} bus;
struct TestWire{void beginTransmission(int){}int endTransmission(){return 0;}} Wire;
struct TestAdc{
    bool begin(int,TestWire*){return true;}void setGain(int){}void startADCReading(uint16_t,bool){}
    bool conversionComplete(){return true;}float computeVolts(int){return 0;}int getLastConversionResults(){return 0;}
} ads;
constexpr int WQ_ADS_ADDRESS=0x48,GAIN_TWOTHIRDS=0,ADS1X15_REG_CONFIG_MUX_SINGLE_0=0,ADS1X15_REG_CONFIG_MUX_SINGLE_1=1;
constexpr bool WQ_ENABLE_OUTPUTS=true;
bool adcReady=false;float adc1=0,adc2=0;
void printStatus(){}
void cleanTick(){++recipeTicks;}
void no2Tick(){++recipeTicks;}void no3Tick(){++recipeTicks;}void nh3Tick(){++recipeTicks;}
bool batchCli(const char*){++networkCommands;return false;}
bool no2Cli(const char*){return false;}bool no3Cli(const char*){return false;}bool nh3Cli(const char*){return false;}

// ACTUAL_FIRMWARE_FUNCTIONS

static size_t batchStatusCount(){
    size_t count=0;
    for(const auto& record:benchConsole.records)
        if(!record.local&&record.text.find("BATCH STATUS {")==0)++count;
    return count;
}
static void requireNoRouteMotion(){
    require(batch.running()&&batch.work==BatchWork::None&&batch.owner==0,"route observation started batch work");
    require(!outputs.gate.armed&&!outputs.gate.channel&&outputs.arms==0&&outputs.pulses==0,"route observation armed or pulsed master outputs");
    require(remoteStops==0&&otherRemoteCommands==0&&recipeTicks==0,"route observation dispatched remote or recipe work");
    require(dirtyStore.mask()==7,"route observation changed dirty evidence");
}

static void estimateViaService(const char* line){
    const auto priorGate=outputs.gate;
    const auto priorNo2=no2.step;const auto priorNo3=no3.step;const auto priorNh3=nh3.step;
    const auto priorBatch=batch.state;const auto priorClean=cleaning.step;
    const auto priorDirty=dirtyStore.mask();const auto priorCal=calMask;
    const auto priorRemoteState=remoteState,priorRemoteChannel=remoteChannel;
    const bool priorLinked=linked,priorSynced=flowSynced;
    // Nonzero values catch an estimate accidentally becoming a recipe preset.
    no2Profile.sourceMs=321;no2Profile.sampleMs=654;no2Profile.r1Ul=987;no2Profile.r2Ul=765;
    no3Profile.sourceMs=123;no3Profile.sampleMs=456;no3Profile.r3Ul=789;
    nh3Profile.sourceMs=432;nh3Profile.sampleMs=543;nh3Profile.r1Ul=654;
    // Exercise the exact service handler in isolation. The surrounding loop
    // continues its ordinary workflow ticks after non-STOP service commands;
    // those ticks are not calculator side effects.
    masterServiceCli(line);
    require(outputs.arms==0&&outputs.pulses==0&&outputs.stops==0,"estimate armed, pulsed or stopped outputs");
    require(outputs.gate.armed==priorGate.armed&&outputs.gate.channel==priorGate.channel
        &&outputs.gate.started==priorGate.started&&outputs.gate.duration==priorGate.duration,"estimate changed output gate");
    require(remoteStops==0&&otherRemoteCommands==0&&polls==0,"estimate sent a remote command or refreshed link");
    require(recipeTicks==0&&networkCommands==0,"estimate dispatched unrelated work");
    require(dirtyStore.mask()==priorDirty&&calMask==priorCal,"estimate changed dirty or calibration evidence");
    require(no2.step==priorNo2&&no3.step==priorNo3&&nh3.step==priorNh3
        &&batch.state==priorBatch&&cleaning.step==priorClean,"estimate changed workflow state");
    require(remoteState==priorRemoteState&&remoteChannel==priorRemoteChannel
        &&linked==priorLinked&&flowSynced==priorSynced,"estimate changed transport observation");
    require(no2Profile.sourceMs==321&&no2Profile.sampleMs==654&&no2Profile.r1Ul==987&&no2Profile.r2Ul==765
        &&no3Profile.sourceMs==123&&no3Profile.sampleMs==456&&no3Profile.r3Ul==789
        &&nh3Profile.sourceMs==432&&nh3Profile.sampleMs==543&&nh3Profile.r1Ul==654,"estimate overwrote a measured profile");
    require(!benchConsole.serviceReply,"estimate left network console routing enabled");
    require(benchConsole.records.empty(),"estimate leaked into the workflow transport");
}

int main(int argc,char** argv){
    require(argc==2,"case required");const std::string test=argv[1];
    if(test=="estimate-uart"){
        benchConsole.service.pending.push_back("estimate");loop();
        require(benchConsole.service.pending.empty()&&Serial.contains("not_measured")&&Serial.contains("300"),"UART did not reach the calculator");
        require(outputs.arms==0&&outputs.pulses==0&&outputs.stops==0&&remoteStops==0&&otherRemoteCommands==0,"UART estimate caused motion");
        require(benchConsole.records.empty()&&!benchConsole.serviceReply,"UART estimate leaked onto workflow transport");
    }else if(test=="estimate-defaults"||test=="estimate-offline"){
        dirtyStore.dirty=0;calMask=0;
        if(test=="estimate-offline"){linked=false;flowSynced=false;}
        estimateViaService("estimate");
        require(Serial.contains("not_measured")&&Serial.contains("300")&&Serial.contains("420")
            &&Serial.contains("150")&&Serial.contains("200"),"estimate omitted nominal values or qualification");
    }else if(test=="estimate-dose"||test=="estimate-prime"){
        dirtyStore.dirty=0;calMask=0;
        estimateViaService(test=="estimate-dose"?"estimate dose 50 40 5":"estimate prime 2500 500");
        require(Serial.contains("not_measured")&&Serial.contains(test=="estimate-dose"?"240":"2945"),"custom estimate incorrect");
    }else if(test=="estimate-invalid"){
        dirtyStore.dirty=0;calMask=0;
        for(const char* line:{"estimate bad","estimate dose","estimate dose 50 50","estimate dose 50 50 5 extra",
            "estimate dose 0 50 5","estimate dose -50 50 5","estimate dose 4294967346 50 5",
            "estimate prime","estimate prime 2500","estimate prime 2500 500 extra",
            "estimate prime -2500 500","estimate prime 0 500","estimate prime 2500 0",
            "estimate prime 4294969796 500","estimate prime 2500 500; prime 1 1000"}){
            Serial.records.clear();estimateViaService(line);
            require(Serial.contains("REJECT"),"malformed estimate was not rejected");
        }
    }else if(test=="estimate-busy-local"||test=="estimate-busy-remote"||test=="estimate-busy-batch"
        ||test=="estimate-busy-no2"||test=="estimate-busy-no3"||test=="estimate-busy-nh3"
        ||test=="estimate-busy-clean"||test=="estimate-clean-fault"){
        if(test=="estimate-busy-local"){outputs.gate.arm(millis());outputs.gate.pulse(1,1000,8,millis());}
        if(test=="estimate-busy-remote"){remoteState=2;remoteChannel=1;}
        if(test=="estimate-busy-batch")batch.start(7,true,millis());
        if(test=="estimate-busy-no2")no2.move(No2Step::Source,millis());
        if(test=="estimate-busy-no3")no3.move(No3Step::Source,millis());
        if(test=="estimate-busy-nh3")nh3.move(Nh3Step::Source,millis());
        if(test=="estimate-busy-clean")cleaning.step=CleanStep::Route;
        if(test=="estimate-clean-fault")cleaning.step=CleanStep::Fault;
        estimateViaService("estimate prime 2500 500");
        require(Serial.contains("REJECT")&&!Serial.contains("not_measured"),"busy estimate produced a calculation");
    }else if(test=="clean-reset-cycle"){
        // Scratch integration can send the exact Kiosk gateway frame to these
        // real handlers and consume their emitted reset/status/matching ACK.
        cleaning.step=CleanStep::Fault;cleaning.mask=1;cleaning.owner=1;dirtyStore.dirty=1;gwSequence.last=1;
        for(const char* probe:{"batch status","clean status"}){cli.pending.push_back(probe);loop();}
        for(const auto& record:benchConsole.records)std::cout<<record.text;
        benchConsole.records.clear();std::cout<<"READY\n"<<std::flush;
        std::string frame;require(bool(std::getline(std::cin,frame)),"gateway frame required");cli.pending.push_back(frame);loop();
        require(cleaning.step==CleanStep::Idle&&dirtyStore.mask()==1,"reset state/dirty mask mismatch");
        for(const char* probe:{"batch status","clean status"}){cli.pending.push_back(probe);loop();}
        for(const auto& record:benchConsole.records)std::cout<<record.text;
    }else if(test=="clean-fault-status"||test=="clean-active-status"){
        cleaning.step=test=="clean-fault-status"?CleanStep::Fault:CleanStep::Route;
        cleaning.mask=7;cleaning.owner=1;cli.pending.push_back("batch status");
        const auto prior=cleaning.step;loop();
        require(benchConsole.contains("BATCH STATUS {"),"batch status was swallowed by cleaning ownership");
        require(cleaning.step==prior,"read-only status changed cleaning state");
        require(remoteStops==0&&otherRemoteCommands==0&&outputs.pulses==0,"read-only status dispatched output command");
        require(dirtyStore.mask()==7,"read-only status changed dirty mask");
        for(const auto& record:benchConsole.records)if(record.text.find("BATCH STATUS {")!=std::string::npos)std::cout<<record.text;
    }else if(test=="route-status-no2"||test=="route-status-no3"||test=="route-status-nh3"){
        const uint8_t id=test=="route-status-no2"?1:test=="route-status-no3"?2:3;
        require(batch.start(batchBit(id),false,millis()),"route fixture batch start");
        batchTick();
        require(routePrompt==id&&benchConsole.contains("BATCH ROUTE "),"eligible route was not offered");
        requireNoRouteMotion();
        benchConsole.records.clear();batchStatus();
        require(batchStatusCount()==1,"explicit route status did not emit exactly one record");
        require(benchConsole.contains("\"route_pending\":"+std::to_string(id)+","),"status omitted or misidentified the pending route");
    }else if(test=="route-withdrawal"){
        require(batch.start(7,true,0),"withdrawal fixture batch start");
        require(batch.beginPrep(3,0)&&batch.endPrep(20000),"withdrawal fixture NH3 prep");
        require(batch.beginPrep(1,21000)&&batch.endPrep(41000),"withdrawal fixture NO2 prep");
        nh3.move(Nh3Step::Reaction,20000);no2.move(No2Step::Reaction,41000);
        testNow=42000;lastGood=testNow;batchTick();
        require(routePrompt==2&&benchConsole.contains("BATCH ROUTE "),"NO3 route fixture was not offered");
        requireNoRouteMotion();benchConsole.records.clear();
        // The operator has not accepted the route. The next preparation's
        // possible image window now conflicts with an existing reaction.
        testNow=101000;lastGood=testNow;
        require(!batch.canPrep(2,testNow),"fixture did not close preparation admission");
        batchTick();
        require(routePrompt==0,"ineligible route remained pending");
        require(batchStatusCount()==1&&benchConsole.contains("\"route_pending\":0,"),"route withdrawal did not publish one cleared status");
        require(batch.started==5&&batch.reacting==5&&batch.imaged==0&&batch.drained==0,"withdrawal changed batch progress");
        require(no2.step==No2Step::Reaction&&nh3.step==Nh3Step::Reaction&&no3.step==No3Step::Idle,"withdrawal changed recipe state");
        requireNoRouteMotion();
        for(int i=0;i<3;++i){++testNow;lastGood=testNow;batchTick();}
        require(routePrompt==0&&batchStatusCount()==1,"closed route emitted repeated status events");
        requireNoRouteMotion();
    }else if(test=="stop-batch"||test=="stop-clean"||test=="stop-no2"||test=="stop-no3"||test=="stop-nh3"){
        if(test=="stop-batch"){batch.start(7,true,millis());no2.move(No2Step::Reaction,millis());}
        if(test=="stop-clean"){cleaning.step=CleanStep::Route;cleaning.mask=7;cleaning.owner=1;}
        if(test=="stop-no2")no2.move(No2Step::Source,millis());
        if(test=="stop-no3")no3.move(No3Step::Source,millis());
        if(test=="stop-nh3")nh3.move(Nh3Step::Source,millis());
        outputs.gate.arm(millis());require(outputs.gate.pulse(1,1000,8,millis()),"pulse fixture");
        benchConsole.service.pending.push_back("stop");cli.pending.push_back("batch route 1");loop();
        require(!outputs.gate.armed&&!outputs.gate.channel,"local STOP did not disarm active master outputs");
        require(remoteStops==1&&otherRemoteCommands==0,"local STOP did not issue exactly one remote STOP");
        require(recipeTicks==0&&networkCommands==0&&!cli.pending.empty(),"workflow or network command ran after local STOP");
        require(dirtyStore.mask()==7,"STOP cleared dirty evidence");
        if(test=="stop-batch")require(batch.state==BatchState::Fault&&no2.step==No2Step::Fault&&benchConsole.contains("BATCH FAULT"),"batch STOP did not fault and publish workflow evidence");
        if(test=="stop-clean")require(cleaning.step==CleanStep::Fault&&benchConsole.contains("CLEAN FAULT"),"clean STOP did not fault and publish workflow evidence");
        if(test=="stop-no2")require(no2.step==No2Step::Fault,"NO2 STOP did not fault recipe");
        if(test=="stop-no3")require(no3.step==No3Step::Fault,"NO3 STOP did not fault recipe");
        if(test=="stop-nh3")require(nh3.step==Nh3Step::Fault,"NH3 STOP did not fault recipe");
        require(!benchConsole.serviceReply,"STOP left service output routing enabled");
    }else if(test=="stop-alias"){
        batch.start(7,true,millis());benchConsole.service.pending.push_back("flow estop");loop();
        require(batch.state==BatchState::Fault&&remoteStops==1,"master UART flow estop did not stop current workflow");
    }else if(test=="blocked-service"||test=="blocked-clean-active"||test=="blocked-clean-fault"){
        if(test=="blocked-service")batch.start(7,true,millis());
        else cleaning.step=test=="blocked-clean-active"?CleanStep::Route:CleanStep::Fault;
        const auto priorClean=cleaning.step;benchConsole.service.pending.push_back("outpulse 1 100");loop();
        require(benchConsole.service.pending.empty(),"busy service command remained queued for a later unsafe state");
        require(!outputs.gate.armed&&outputs.pulses==0&&otherRemoteCommands==0,"movement service bypassed workflow ownership");
        require(test=="blocked-service"?batch.running():cleaning.step==priorClean,"rejected movement service altered current workflow");
    }else if(test=="generation-outpulse"||test=="generation-prime"||test=="generation-calpulse"){
        loop(); // Initialize the real loop's remembered transport generation.
        ++benchConsole.generation;linked=true;flowSynced=true;
        benchConsole.service.pending.push_back(test=="generation-outpulse"?"outpulse 1 100":test=="generation-prime"?"prime 1 100":"calpulse 1 100");
        loop();
        require(!linked&&!flowSynced,"service motion ran before lost-TLS generation invalidation");
        require(outputs.arms==0&&outputs.pulses==0&&otherRemoteCommands==0,"lost-TLS service command armed or pulsed outputs");
        require(!outputs.gate.armed&&!outputs.gate.channel,"lost-TLS service command left outputs active");
    }else require(false,"unknown case");
    std::cout<<"PASS "<<test<<'\n';
}
