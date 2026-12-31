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
uint16_t lastCommand=0,lastAmount=0;
bool command(uint16_t ch,uint16_t amount){lastCommand=ch;lastAmount=amount;if(ch==0)++remoteStops;else ++otherRemoteCommands;return true;}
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
constexpr bool WQ_ENABLE_BATCH_SUPERVISED=true,WQ_ENABLE_NO2_SUPERVISED=true,
    WQ_ENABLE_NO3_SUPERVISED=true,WQ_ENABLE_NH3_SUPERVISED=true;
uint32_t imageId=0,no3ImageId=0,nh3ImageId=0;
char nh3SessionId[17]="";
uint32_t esp_random(){return 1;}
void nh3NewSession(){}
#ifdef WQ_USB_BENCH
uint16_t dropMask=0,no2Seq=0,receiptSeq=0,receiptResult=0;
uint32_t issuedAt=0;
bool no2Preflight();
bool no2Cli(const char*);
void no2Tick();
bool confirmImageLink(){return false;}
#else
bool no2Preflight(){return true;}
void no2Tick(){++recipeTicks;}
bool no2Cli(const char*){return false;}
#endif
bool no3Preflight(){return true;}
bool nh3Preflight(){return true;}
uint32_t cleanPulseAt=0;
void no3Tick(){++recipeTicks;}void nh3Tick(){++recipeTicks;}
bool batchCli(const char*){++networkCommands;return false;}
bool no3Cli(const char*){return false;}bool nh3Cli(const char*){return false;}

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

int main(int argc,char** argv){
    require(argc==2,"case required");const std::string test=argv[1];
    if(test=="usb-isolation"){
        benchConsole.service.pending.push_back("usb status");loop();
        benchConsole.service.pending.push_back("gw 0123456789abcdef 1 0123456789abcdef0123456789abcdef clean profile 1 0 500 60000 301 400 2");loop();
        require(!Serial.contains("USB MASTER")&&!gwSequence.last&&!cleanProfiles[0].valid(),"production accepted USB recipes");
#ifdef WQ_USB_BENCH
    }else if(test=="drop-no2"){
        dirtyStore.dirty=0;
        masterServiceCli("usb status");
        masterServiceCli("gw 0123456789abcdef 1 0123456789abcdef0123456789abcdef no2 drops 0 1000 5 7 500 800");
        require(gwAccepted&&no2Profile.drops[0]==5&&no2Profile.drops[1]==7&&!no2Profile.r1Ul,"drop unit confused");
        require(!batchStart(1,false)&&!otherRemoteCommands,"volume mask cannot substitute");
        dropMask=3;calMask=0;
        require(batchStart(1,false)&&otherRemoteCommands==2&&lastCommand==CHECK_DROP_BASE+2&&lastAmount==7,"missing exact drop preflight");
        require(no2.start(no2Profile,millis(),true)&&no2.confirm(millis()),"start reagent");
        no2Tick();
        require(lastCommand==DROP_COMMAND_BASE+1&&lastAmount==5,"wrong CH1 drop count");
        receiptSeq=no2Seq;receiptResult=2;no2Tick();
        require(no2.confirm(millis()),"mix");
        no2Tick();
        require(lastCommand==DROP_COMMAND_BASE+2&&lastAmount==7,"wrong CH2 drop count");
    }else if(test=="usb-supervision"||test=="usb-stop-batch"){
        auto service=[](std::string cmd){benchConsole.service.pending.push_back(cmd);loop();};
        auto gw=[&](int seq,std::string cmd){
            service("gw 0123456789abcdef "+std::to_string(seq)+" 0123456789abcdef0123456789abcdef "+cmd);
        };
        gw(1,"clean profile 1 0 500 60000 301 400 2");
        require(!gwSequence.last&&Serial.contains("GW ERROR status_required"),"missing USB status accepted");
        service("usb status");
        require(Serial.contains("USB MASTER 0123456789abcdef 0 1 0 0 0 0"),"missing USB snapshot");
        if(test=="usb-supervision"){
            for(int i=1;i<=3;++i)gw(i,"clean profile "+std::to_string(i)+" 0 500 60000 301 400 2");
            gw(4,"clean start 7");
            require(gwSequence.last==4&&cleaning.step==CleanStep::Route&&!outputs.arms,"did not wait for route");
            gw(4,"clean route 1");
            require(cleaning.step==CleanStep::Route&&!outputs.arms,"duplicate sequence accepted");
            gw(5,"clean route 1");
            require(outputs.gate.armed&&outputs.gate.channel,"expected drain after confirmation");
        }else{
            require(batch.start(7,true,millis()),"scheduled batch fixture");
        }
        testNow+=5000;
        service("usb status"); // a late heartbeat must not revive either workflow
        require(!outputs.gate.channel&&!outputs.gate.armed&&remoteStops==1,"watchdog did not stop outputs");
        require(Serial.contains("USB FAULT supervision_lost"),"watchdog event not reported");
        require(test=="usb-supervision"?cleaning.step==CleanStep::Fault:batch.state==BatchState::Fault,"workflow did not latch fault");
        require(dirtyStore.mask()==7,"timeout cleared dirty state");
#endif
    }else if(test=="shared-relays"){
        for(const char* cmd:{"outpulse 1 250","outpulse 0 250","outpulse 9 250"}){
            benchConsole.service.pending.push_back(cmd);loop();
            require(!outputs.arms&&!outputs.pulses,"reserved relay accepted");
        }
        for(unsigned ch=2;ch<=8;ch++){
            benchConsole.service.pending.push_back("outpulse "+std::to_string(ch)+" 250");loop();
            require(outputs.gate.channel==ch&&outputs.gate.duration==250,"assigned relay rejected");
            benchConsole.service.pending.push_back("stop");loop();
            require(!outputs.gate.channel&&!outputs.gate.armed,"STOP failed");
        }
        require(outputs.pulses==7,"wrong relay count");
    }else if(test=="shared-fill"){
        no2Profile={0,1250,100,100,300,600};
        no3Profile={100,1250,100,100,100,400,600};
        nh3Profile={0,1250,100,100,500,600};
        dirtyStore.dirty=0;
        ++no3Profile.sampleMs;
        require(!batchStart(7,false)&&dirtyStore.clean(),"mismatched fill time accepted");
        --no3Profile.sampleMs;
        for(uint8_t mask=1;mask<=7;mask++){
            batch=BatchPlan{};no2=No2Recipe{};no3=No3Recipe{};nh3=Nh3Recipe{};
            dirtyStore.dirty=0;
            require(batchStart(mask,mask==7)&&dirtyStore.mask()==7,"incomplete dirty mask");
            unsigned fills=0;
            while(auto id=batch.nextPrep()){
                batchTick();
                require(batchBeginPrep(id),"failed to start selected assay");
                if(!strcmp(batchStep(id),"sample"))++fills;
                else require(!strcmp(batchStep(id),"confirm_sample"),"missing volume confirmation");
                // Stand in for supervised dosing and mixing before the next route.
                if(id==1)no2.move(No2Step::Reaction,millis());
                if(id==2)no3.move(No3Step::Reaction,millis());
                if(id==3)nh3.move(Nh3Step::Reaction,millis());
                require(batch.endPrep(millis()),"failed to enter reaction");
            }
            require(fills==1,"expected one shared sample per batch");
        }
    }else if(test=="shared-rinse"||test=="stop-flush"||test=="link-flush"||test=="stop-soak"){
        dirtyStore.dirty=0;
        cleanCli("clean profile 1 0 500 60000 301 400 2");
        cleanCli("clean profile 2 100 500 60000 302 400 2");
        cleanCli("clean profile 3 0 500 60000 303 400 2");
        cleanCli("clean start 1");
        require(cleaning.step==CleanStep::Idle&&dirtyStore.clean(),"partial rinse accepted");
        cleanCli("clean start 7");
        require(cleaning.step==CleanStep::Route&&dirtyStore.mask()==7,"missing shared rinse journal");
        cleanCli("clean route 1");
        auto pulse=[](unsigned channel,unsigned ms){
            poll();cleanTick();
            require(outputs.gate.outputMask()==(1u<<(channel-1))&&outputs.gate.duration==ms,"wrong rinse pulse");
            loop();
            if(channel==6)require(benchConsole.twin.channel==6&&!benchConsole.twin.vial,"rinse shown as single vial");
            testNow+=ms;poll();outputs.tick(millis());cleanTick();
            require(!outputs.gate.armed&&!outputs.gate.channel&&dirtyStore.mask()==7,"premature release");
        };
        pulse(3,301);pulse(4,302);pulse(5,303);pulse(7,400);
        pulse(6,500);
        require(cleaning.step==CleanStep::Settle,"missing rinse soak");
        testNow+=59999;poll();cleanTick();
        require(cleaning.step==CleanStep::Settle&&!outputs.gate.outputMask(),"early second fill");
        if(test!="stop-soak"){
            ++testNow;cleanTick();cleanTick();
            require(cleaning.cycle==2&&outputs.gate.outputMask()==0x3c,"expected Y3-Y6 together");
            loop();
            require(benchConsole.twin.relayMask==60&&!benchConsole.twin.vial,"missing shared rinse observation");
        }
        if(test!="shared-rinse"){
            if(test=="link-flush"){linked=false;cleanTick();}
            else{benchConsole.service.pending.push_back("stop");loop();}
            require(cleaning.step==CleanStep::Fault&&dirtyStore.mask()==7,"rinse fault not latched");
            testNow+=60000;poll();cleanTick();
            require(!outputs.gate.armed&&!outputs.gate.outputMask(),"rinse restarted after interruption");
            return 0;
        }
        auto advance=[](unsigned ms,unsigned mask){
            testNow+=ms;poll();outputs.tick(millis());cleanTick();
            require(outputs.gate.outputMask()==mask,"incorrect simultaneous rinse timing");
        };
        advance(499,0x3c);advance(1,0x1c);
        require(cleaning.step==CleanStep::Drain,"missing valve drain phase");
        advance(300,0x1c);advance(1,0x18);advance(1,0x10);advance(1,0);
        pulse(7,400);
        require(cleaning.step==CleanStep::Verify&&outputs.pulses==7,"unexpected rinse pulse count");
        cleanCli("clean verify 1");cleanCli("clean verify 2");
        require(dirtyStore.mask()==7,"partial verification cleared journal");
        cleanCli("clean verify 3");
        require(cleaning.step==CleanStep::Complete&&dirtyStore.clean(),"rinse verification incomplete");
    }else if(test=="twin"){
        cleaning.step=CleanStep::InitialDrain;cleaning.owner=2;
        cleaning.profiles[1].drainMs=100;cleanPulseAt=millis();cleanIssued=true;
        outputs.gate.arm(millis());
        require(outputs.gate.pulse(4,100,7,millis()),"master pulse fixture");
        loop();
        const auto first=benchConsole.twin;
        require(first.at==testNow&&first.linked&&first.channel==4&&first.vial==2,"wrong master observation");
        require(outputs.gate.channel==4&&outputs.pulses==0&&otherRemoteCommands==0,"observation changed motion");
        testNow+=LINK_LEASE_MS;loop();
        require(!benchConsole.twin.linked&&!benchConsole.twin.channel,"stale master signal");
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
        if(test=="stop-no2")no2.move(No2Step::Sample,millis());
        if(test=="stop-no3")no3.move(No3Step::Sample,millis());
        if(test=="stop-nh3")nh3.move(Nh3Step::Sample,millis());
        outputs.gate.arm(millis());require(outputs.gate.pulse(2,1000,8,millis()),"pulse fixture");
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
        const auto priorClean=cleaning.step;benchConsole.service.pending.push_back("outpulse 6 250");loop();
        require(benchConsole.service.pending.empty(),"busy service command remained queued for a later unsafe state");
        require(!outputs.gate.armed&&outputs.pulses==0&&otherRemoteCommands==0,"movement service bypassed workflow ownership");
        require(test=="blocked-service"?batch.running():cleaning.step==priorClean,"rejected movement service altered current workflow");
    }else if(test=="generation-outpulse"||test=="generation-prime"||test=="generation-calpulse"){
        loop(); // Initialize the real loop's remembered transport generation.
        ++benchConsole.generation;linked=true;flowSynced=true;
        benchConsole.service.pending.push_back(test=="generation-outpulse"?"outpulse 6 250":test=="generation-prime"?"prime 1 100":"calpulse 1 100");
        loop();
        require(!linked&&!flowSynced,"service motion ran before lost-TLS generation invalidation");
        require(outputs.arms==0&&outputs.pulses==0&&otherRemoteCommands==0,"lost-TLS service command armed or pulsed outputs");
        require(!outputs.gate.armed&&!outputs.gate.channel,"lost-TLS service command left outputs active");
    }else require(false,"unknown case");
    std::cout<<"PASS "<<test<<'\n';
}
