#include "tests/firmware_dispatch_common.h"

bool linkSeen=true;PulseReceipt receipt;Replay replay;FlowLease flowLease;
uint32_t lastLink=1000,lastSample=1000;uint16_t temperature=INVALID_TEMP;
struct TestCamera{
    CameraGate gate;bool cancelled=false;int cancelCalls=0;
    void cancel(){++cancelCalls;if(gate.busy())cancelled=true;}
    void tick(){if(cancelled)gate.finish(true);}
    bool request(uint32_t id,bool armed){return gate.request(id,armed,millis());}
} camera;
struct TestCalibration{
    int handled=0;uint16_t mask(){return 0x7f;}
    bool duration(uint8_t,uint16_t,uint16_t& ms){ms=100;return true;}
    bool handle(const char*){++handled;return true;}
} calibration;
struct TestRtd{float temperature(float,float){return 25;}uint8_t readFault(){return 0;}void clearFault(){}} rtd;
bool rtdReady=false;
void sensorCheckRead(TestRtd&,bool,float){}
struct TestBus{
    uint8_t peer[16]={1};int receives=0;
    std::deque<std::vector<uint8_t>> incoming;std::vector<std::vector<uint8_t>> responses;
    const uint8_t* peerSession(){return peer;}
    size_t receive(uint8_t* b){++receives;if(incoming.empty())return 0;auto row=incoming.front();incoming.pop_front();memcpy(b,row.data(),row.size());return row.size();}
    void send(const uint8_t* b,size_t n){responses.emplace_back(b,b+n);}
} bus;

// ACTUAL_FIRMWARE_FUNCTIONS

void queueCommand(uint16_t sequence,uint16_t channel,uint16_t value){
    uint8_t frame[15]={UNIT,16,0,16,0,3,6};put(frame+7,sequence);put(frame+9,channel);put(frame+11,value);
    bus.incoming.emplace_back(frame,frame+seal(frame,13));
}
int main(int argc,char** argv){
    require(argc==2,"case required");const std::string test=argv[1];
    flowLease.poll(bus.peerSession(),millis());flowLease.stopAccepted();
    if(test=="twin"){
        outputs.gate.arm(millis());
        require(outputs.gate.pulse(5,100,7,millis()),"slave pulse fixture");
        loop();
        const auto first=benchConsole.twin;
        require(first.linked&&first.channel==5&&!first.vial,"wrong slave observation");
        require(outputs.gate.channel==5&&outputs.pulses==0&&bus.responses.empty(),"observation changed motion");
        testNow+=LINK_LEASE_MS;loop();
        require(!benchConsole.twin.linked&&!benchConsole.twin.channel,"stale slave signal");
    }else if(test=="stop-pulse"||test=="stop-alias"){
        outputs.gate.arm(millis());require(outputs.gate.pulse(1,1000,7,millis()),"pulse fixture");
        receipt.begin(1);replay.save(1,1,1000);
        benchConsole.service.pending.push_back(test=="stop-alias"?"flow estop":"stop");loop();
        require(!outputs.gate.armed&&!outputs.gate.channel,"slave UART STOP did not disarm running pulse");
        require(receipt.result==3,"slave UART STOP did not mark pulse interrupted");
        require(flowLease.estopped&&!flowLease.synced,"slave UART STOP did not latch flow E-stop");
        require(!replay.ackValid&&replay.seq==1,"slave UART STOP did not invalidate cached motion ACK while retaining boundary");
        require(bus.receives==0,"radio command processing preceded local STOP");
    }else if(test=="stop-camera"){
        require(camera.gate.request(5,false,millis()),"camera fixture");camera.gate.receiving(millis());
        benchConsole.service.pending.push_back("stop");loop();
        require(camera.cancelled&&camera.cancelCalls==1,"slave UART STOP did not cancel active camera");
        require(flowLease.estopped&&!outputs.gate.armed,"camera STOP did not preserve disarmed E-stop state");
    }else if(test=="stop-before-radio"){
        queueCommand(1,CMD_ARM,0);benchConsole.service.pending.push_back("stop");loop();
        require(bus.receives==0&&bus.incoming.size()==1&&outputs.arms==0,"queued remote ARM ran before UART STOP");
        loop();require(outputs.arms==0&&!outputs.gate.armed,"next-loop remote ARM bypassed latched E-stop");
        require(!bus.responses.empty()&&bus.responses.back()[1]==0x90,"blocked ARM was not rejected");
        queueCommand(1,VOLUME_COMMAND_BASE+1,100);loop();
        require(outputs.pulses==0&&!outputs.gate.channel,"queued dose bypassed latched E-stop");
    }else if(test=="no-local-clear"){
        flowLease.estop();benchConsole.service.pending.push_back("flow clear");loop();
        require(flowLease.estopped&&!flowLease.synced,"service path silently cleared the E-stop latch");
    }else require(false,"unknown case");
    require(!benchConsole.serviceReply,"service command left output routing enabled");
    std::cout<<"PASS "<<test<<'\n';
}
