#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_MAX31865.h>
#include "../shared/WaterBus.h"
#include "../shared/EspNowBenchWatchdog.h"
#include "../shared/Inventory.h"
#include "../shared/WifiOnboarding.h"
#include "../shared/Integration.h"
#include "CameraSession.h"
#include "CalibrationStore.h"
#include "../shared/No2Recipe.h"
#include "SensorCheck.h"
#ifndef WQ_ENABLE_CAL_PULSE
#define WQ_ENABLE_CAL_PULSE 0
#endif
#if WQ_SLAVE_WIFI_RECOVERY
#include "SlaveWifiMonitor.h"
#endif
using namespace wq;
Outputs outputs(SLAVE_PUMPS,8);WaterBus bus(Serial1);Line cli;Replay replay;CameraSession camera;CalibrationStore calibration;
bool linkSeen=false;PulseReceipt receipt;
#if WQ_ESPNOW_FLOW
FlowLease flowLease;
#endif
#if WQ_ESPNOW_DRYRUN
DryRun dryRun;
void dryStatus(const char* reason,unsigned prevChannel=0,unsigned prevArmed=0){
    benchConsole.printf("DRY %s simulated armed=%u ch=%u sync=%u arms=%lu pulses=%lu stops=%lu estop=%u prev_ch=%u prev_armed=%u\n",reason,
        unsigned(dryRun.simulated.armed),unsigned(dryRun.simulated.channel),unsigned(dryRun.synced),
        (unsigned long)dryRun.arms,(unsigned long)dryRun.pulses,(unsigned long)dryRun.stops,
        unsigned(dryRun.estopped),prevChannel,prevArmed);
}
#endif
Adafruit_MAX31865 rtd(10,&SPI);
uint32_t lastLink=0,lastSample=0;bool rtdReady=false;
uint16_t temperature=INVALID_TEMP;
#ifndef WQ_PT100_WIRES
#define WQ_PT100_WIRES 2
#endif
// No temperature publication until wiring/reference verified.
#ifndef WQ_ENABLE_PT100
#define WQ_ENABLE_PT100 0
#endif
#ifndef WQ_PT100_RREF
#define WQ_PT100_RREF 430.0f
#endif
#if WQ_WIFI_PT100_DIAG
static_assert(WQ_WIFI_SENSOR_RAW && WQ_PT100_WIRES==3 && !WQ_ENABLE_PT100 &&
    !WQ_CONTROL_AVAILABLE && !WQ_ENABLE_CAL_PULSE && !WQ_ENABLE_RS485 &&
    !WQ_ESPNOW_READONLY && !WQ_ESPNOW_FLOW && !WQ_FLOW_PHYSICAL,
    "PT100 diagnostics require an isolated 3-wire Slave with all control disabled");
#endif
void tickLoads(uint32_t now){
#if WQ_ESPNOW_FLOW
    if(flowLease.tick(now)){receipt.interrupt();outputs.stop();replay.invalidateMotionReplay();linkSeen=false;benchConsole.println("FLOW LINK_EXPIRED; disarmed");}
#endif
    if(!linkSeen||elapsed(now,lastLink,LINK_LEASE_MS)){receipt.interrupt();outputs.stop();replay.invalidateMotionReplay();return;}
    const bool was=outputs.gate.channel!=0;
    const bool due=was&&elapsed(now,outputs.gate.started,outputs.gate.duration);
    outputs.tick(now);
    if(was&&!outputs.gate.channel)receipt.finish(due);
}
void consoleStop(){
#if WQ_ESPNOW_FLOW
    flowLease.estop();
#endif
    receipt.interrupt();outputs.stop();camera.cancel();replay.invalidateMotionReplay();
#if WQ_ESPNOW_FLOW
    benchConsole.println("FLOW ESTOP latched");
#else
    benchConsole.println("STOP");
#endif
}
#if defined(WQ_PRODUCTION_CANDIDATE) && WQ_FLOW_PHYSICAL && WQ_WIFI_TRANSPORT
bool productionServiceCommand(const char* service){
    benchConsole.serviceReply=true;
    const bool stopping=!strcmp(service,"stop")||!strcmp(service,"flow estop");
    if(stopping)consoleStop();
    else if(!strcmp(service,"status")
#if defined(WQ_USB_BENCH)
            || !strcmp(service,"usb status")
#endif
    ){
        // Keep the original PUMP_IO and armed/ch lines for calibration clients.
        Serial.printf("CAM UART state=%u estop=%u\n",unsigned(camera.gate.state(outputs.gate)),unsigned(flowLease.estopped));
#if defined(ARDUINO) && WQ_ENABLE_OUTPUTS
        // GPIO pad levels only. They do not establish motor current or liquid flow.
        uint8_t highMask=0;
        for(unsigned i=0;i<8;++i)
            if(digitalRead(SLAVE_PUMPS[i])==HIGH) highMask|=uint8_t(1u<<i);
        Serial.printf("PUMP_IO active_low=%u high_mask=0x%02x\n",unsigned(WQ_ACTIVE_LEVEL==LOW),unsigned(highMask));
#endif
        Serial.printf("armed=%u ch=%u\n",unsigned(outputs.gate.armed),unsigned(outputs.gate.channel));
#if defined(WQ_USB_BENCH)
        if(!strcmp(service,"usb status")){
            calibration.printDrops();
            Serial.printf("USB SLAVE %u\n",unsigned(calibration.mask()));
        }
#endif
    }
    else if(!strncmp(service,"capture ",8)){
        const char* digits=service+8;
        uint32_t id=0;
        bool valid=*digits>='1'&&*digits<='9';
        for(const char* p=digits;valid&&*p;++p){
            const unsigned d=unsigned(*p-'0');
            if(d>9||id>(UINT32_MAX-d)/10u)valid=false;
            else id=id*10u+d;
        }
        if(!valid)Serial.println("SERVICE REJECT capture_id");
        else if(flowLease.estopped||outputs.gate.armed||outputs.gate.channel||
                !camera.request(id,outputs.gate.armed,true))
            Serial.printf("CAM ERROR %lu not_ready_or_busy\n",(unsigned long)id);
        else Serial.printf("CAM WAIT %lu\n",(unsigned long)id);
    }
    else if(!strncmp(service,"cal ",4)&&!outputs.gate.armed&&camera.gate.canArm()){
        if(!calibration.handle(service))Serial.println("CAL ERROR syntax");
    }else Serial.println("SERVICE REJECT busy or unsupported");
    benchConsole.serviceReply=false;
    return stopping;
}
#endif
void exception(uint8_t fn,uint8_t code){uint8_t r[5]={UNIT,uint8_t(fn|0x80),code};bus.send(r,seal(r,3));}
void handle(const uint8_t* b,size_t n){
    if(!valid(b,n)||b[0]!=UNIT)return;
    if(b[1]==3){
        if(n!=8||word(b+2)!=0||(word(b+4)!=8 && !(WQ_FLOW_PHYSICAL&&word(b+4)==10))){exception(3,2);return;}
        tickLoads(millis());lastLink=millis();linkSeen=true;
#if WQ_ESPNOW_FLOW
        if(flowLease.poll(bus.peerSession(),lastLink)){receipt.interrupt();outputs.stop();replay.invalidateMotionReplay();}
#endif
#if WQ_ESPNOW_DRYRUN
        const bool wasSynced=dryRun.synced;
        dryRun.poll(bus.peerSession(),millis());
        if(wasSynced&&!dryRun.synced)dryStatus("SESSION_RESET");
#endif
        const bool extended=word(b+4)==10;
        uint8_t r[25]={UNIT,3,uint8_t(extended?20:16)};
        put(r+3,camera.gate.state(outputs.gate));
        put(r+5,outputs.gate.channel);put(r+7,temperature);put(r+9,replay.seen?replay.seq:0);
        put(r+11,calibration.mask()
#if defined(WQ_USB_BENCH)
            |(calibration.dropMask()<<8)
#endif
#if WQ_ESPNOW_FLOW
            |(flowLease.synced&&!flowLease.estopped?0x8000:0)
#endif
        );put(r+13,DOSING_PROTOCOL);
        put(r+15,receipt.sequence);put(r+17,receipt.result);
        if(extended){
#if WQ_WIFI_SENSOR_RAW
            const float ph=(!outputs.gate.armed&&camera.gate.canArm())?sensorPinMillivolts(PH_ADC_PIN):NAN;
            const float tds=(!outputs.gate.armed&&camera.gate.canArm())?sensorPinMillivolts(TDS_ADC_PIN):NAN;
            put(r+19,isfinite(ph)?uint16_t(ph):0xffff);
            put(r+21,isfinite(tds)?uint16_t(tds):0xffff);
#else
            put(r+19,0xffff);put(r+21,0xffff);
#endif
        }
        bus.send(r,seal(r,extended?23:19));return;
    }
#if WQ_ESPNOW_DRYRUN
    // All radio writes terminate here. Never fall through to physical commands.
    if(b[1]==16){
        const auto result=dryRun.command(b,n,bus.peerSession(),millis());
        if(result==DryResult::Reject){dryStatus("REJECT");exception(16,3);return;}
        dryStatus(result==DryResult::Duplicate?"DUPLICATE":"ACCEPTED");
        uint8_t r[8];memcpy(r,b,6);bus.send(r,seal(r,6));return;
    }
#endif
    if(b[1]!=16){exception(b[1],1);return;}
    if(n!=15||word(b+2)!=16||word(b+4)!=3||b[6]!=6){exception(16,3);return;}
    uint16_t seq=word(b+7),ch=word(b+9),ms=word(b+11);
    uint32_t now=millis();tickLoads(now);
#if defined(WQ_WIFI_TRANSPORT) && WQ_WIFI_TRANSPORT
    static uint32_t cameraGeneration=benchConsole.sessionGeneration();
    const uint32_t currentGeneration=benchConsole.sessionGeneration();
    if(cameraGeneration!=currentGeneration){
        cameraGeneration=currentGeneration;
        camera.cancel();
        if(!outputs.gate.armed)camera.tick();
    }
#endif
#if WQ_ESPNOW_FLOW
    if(!flowLease.permit(bus.peerSession(),ch,now)){
        // Authenticated STOP must de-energize even when the lease expired.
        // Do not synchronize a new session or authorize motion here.
        if(ch==0&&ms==0){receipt.interrupt();outputs.stop();camera.cancel();replay.invalidateMotionReplay();}
        Serial.printf("FLOW REJECT lease ch=%u seen=%u synced=%u estop=%u age=%lu\n",unsigned(ch),unsigned(flowLease.seen),unsigned(flowLease.synced),unsigned(flowLease.estopped),(unsigned long)(now-flowLease.last));
        exception(16,3);return;
    }
#endif
    // STOP always wins, even if sequence reused.
    bool ok=false;
    if(ch==0&&ms==0){receipt.interrupt();outputs.stop();camera.cancel();replay.invalidateMotionReplay();ok=true;
#if WQ_ESPNOW_FLOW
        flowLease.stopAccepted();
#endif
    }
    else if(replay.identical(seq,ch,ms)){ok=true;} // acknowledge without re-execution
    else if(!nextSequence(replay,seq)){Serial.printf("FLOW REJECT sequence got=%u previous=%u\n",unsigned(seq),unsigned(replay.seq));exception(16,3);return;}
    else if(ch==CMD_CAPTURE&&ms==0&&linkSeen&&!elapsed(now,lastLink,LINK_LEASE_MS)){
        ok=camera.request(seq?seq:65536,outputs.gate.armed);
    }
    else if(ch==CMD_ARM&&ms==0&&linkSeen&&!outputs.gate.channel&&camera.gate.canArm()&&!elapsed(now,lastLink,LINK_LEASE_MS)){ok=outputs.arm(now);}
    else if(linkSeen&&camera.gate.canArm()&&!elapsed(now,lastLink,LINK_LEASE_MS)){
        if(ch>=1&&ch<=7&&(WQ_ENABLE_CAL_PULSE||WQ_FLOW_SIMULATED)&&ms>=CAL_MIN_MS&&ms<=MAX_PULSE_MS){
            ok=outputs.pulse(ch,ms,7,now);if(ok)receipt.begin(seq);
        }else if(WQ_FLOW_PHYSICAL&&WQ_ENABLE_CAL_PULSE&&ch>PRIME_COMMAND_BASE&&ch<=PRIME_COMMAND_BASE+7&&ms>=CAL_MIN_MS&&ms<=MAX_PRIME_MS){
            ok=outputs.prime(uint8_t(ch-PRIME_COMMAND_BASE),ms,now);
        }else if(ch>VOLUME_COMMAND_BASE&&ch<=VOLUME_COMMAND_BASE+7){
            const uint8_t pump=uint8_t(ch-VOLUME_COMMAND_BASE);uint16_t duration=0;
            if(calibration.duration(pump,ms,duration))ok=outputs.pulse(pump,duration,7,now);
            if(ok)receipt.begin(seq);
        }else if(ch>CHECK_VOLUME_BASE&&ch<=CHECK_VOLUME_BASE+7&&!outputs.gate.armed){
            uint16_t duration=0;ok=calibration.duration(uint8_t(ch-CHECK_VOLUME_BASE),ms,duration);
#if defined(WQ_USB_BENCH)
        }else if(ch>CHECK_DROP_BASE&&ch<=CHECK_DROP_BASE+7&&!outputs.gate.armed){
            uint16_t duration=0;ok=calibration.dropDuration(uint8_t(ch-CHECK_DROP_BASE),ms,duration);
        }else if(ch>DROP_COMMAND_BASE&&ch<=DROP_COMMAND_BASE+7&&outputs.gate.armed){
            const uint8_t pump=uint8_t(ch-DROP_COMMAND_BASE);uint16_t duration=0;
            if(calibration.dropDuration(pump,ms,duration))ok=outputs.pulse(pump,duration,7,now);
            if(ok)receipt.begin(seq);
#endif
        }
    }
    if(!ok){Serial.printf("FLOW REJECT output ch=%u ms=%u enabled=%u armed=%u active=%u camera_ready=%u link=%u age=%lu\n",unsigned(ch),unsigned(ms),unsigned(WQ_ENABLE_CAL_PULSE),unsigned(outputs.gate.armed),unsigned(outputs.gate.channel),unsigned(camera.gate.canArm()),unsigned(linkSeen),(unsigned long)(now-lastLink));exception(16,3);return;}
    replay.save(seq,ch,ms);
#if !WQ_ESPNOW_FLOW
    lastLink=now;
#endif
    uint8_t r[8];memcpy(r,b,6);bus.send(r,seal(r,6));
}
void setup(){
    outputs.begin();benchConsole.begin(115200);calibration.begin();bus.begin(9,8);
    SPI.begin(12,13,11,10);
    sensorAdcBegin();
    if(WQ_ENABLE_PT100||WQ_SLAVE_SENSOR_CHECK||WQ_WIFI_PT100_DIAG){
        rtdReady=rtd.begin(WQ_PT100_WIRES==3?MAX31865_3WIRE:WQ_PT100_WIRES==4?MAX31865_4WIRE:MAX31865_2WIRE);
        if(rtdReady)rtd.enable50Hz(true);
    }
    sensorCheckBegin(rtdReady,WQ_PT100_WIRES,WQ_PT100_RREF);
    benchConsole.println("Slave V2: remote ARM/calibration pulse/volume/capture, local status | stop | inventory | capture ID | cal list");
    inventory(false,true);
#if WQ_SLAVE_WIFI_RECOVERY
    observeSlaveWifi();
#endif
    startWifiOnboarding(false); startBenchConsole();
#if WQ_ESPNOW_DRYRUN || WQ_ESPNOW_FLOW
    benchWatchdogBegin();
#endif
}
void loop(){
#if WQ_ESPNOW_DRYRUN || WQ_ESPNOW_FLOW
    benchWatchdogTick(&outputs);
#endif
    uint32_t now=millis();tickLoads(now);
#if WQ_SLAVE_WIFI_RECOVERY
    maintainSlaveWifi(now);
#endif
#if defined(WQ_PRODUCTION_CANDIDATE) && WQ_FLOW_PHYSICAL && WQ_WIFI_TRANSPORT
    // Local STOP wins before a queued radio command can arm or pulse this loop.
    if(const char* service=benchConsole.serviceLine()){
        if(productionServiceCommand(service))return;
    }
#endif
#if WQ_ESPNOW_DRYRUN
    const bool wasSynced=dryRun.synced,wasArmed=dryRun.simulated.armed;
    const uint8_t wasChannel=dryRun.simulated.channel;
    dryRun.tick(now);
    if(wasSynced&&!dryRun.synced)dryStatus("LINK_EXPIRED",wasChannel,wasArmed);
    else if(wasArmed!=dryRun.simulated.armed||wasChannel!=dryRun.simulated.channel)dryStatus("TIMER");
#endif
    uint8_t buf[64];size_t n=bus.receive(buf);if(n)handle(buf,n);
#if defined(WQ_PRODUCTION_CANDIDATE) && WQ_FLOW_PHYSICAL && WQ_WIFI_TRANSPORT
    const uint32_t observed=millis();
    benchConsole.observeTwin(observed,outputs.gate.channel,linkSeen&&!elapsed(observed,lastLink,LINK_LEASE_MS),0);
#endif
#if WQ_WIFI_SENSOR_RAW
    static uint32_t lastWifiSensorSample=0;
    if(!outputs.gate.armed&&camera.gate.canArm()&&elapsed(now,lastWifiSensorSample,1000)){
        lastWifiSensorSample=now;
        sendWifiSensorRaw(rtd,rtdReady);
    }
#endif
    // MAX31865 library conversion blocks ~75ms. Never sample during active dosing;
    // this avoids delaying OFF timing. Publish invalid if old temperature too stale.
    if(WQ_SLAVE_SENSOR_CHECK&&!outputs.gate.armed&&camera.gate.canArm()&&elapsed(now,lastSample,1000)){
        lastSample=now;sensorCheckRead(rtd,rtdReady,WQ_PT100_RREF);
    }else if(WQ_ENABLE_PT100&&rtdReady&&!outputs.gate.armed&&camera.gate.canArm()&&elapsed(now,lastSample,1000)){
        lastSample=now;float c=rtd.temperature(100.0f,WQ_PT100_RREF);uint8_t fault=rtd.readFault();
        temperature=(!fault&&isfinite(c)&&c>=-10&&c<=60)?uint16_t(int16_t(lroundf(c*100))):INVALID_TEMP;
        if(fault)rtd.clearFault();
    }
    if(elapsed(now,lastSample,3000))temperature=INVALID_TEMP;
    const char* s=cli.read();
    if(s){
#if WQ_ESPNOW_FLOW
        if(!strcmp(s,"flow estop")||!strcmp(s,"stop")){consoleStop();return;}
        if(!strcmp(s,"flow clear")){flowLease.clear();outputs.stop();benchConsole.println("FLOW ESTOP cleared; remote STOP required");return;}
#endif
#if WQ_ESPNOW_DRYRUN
        if(!strcmp(s,"dry status")){dryStatus("STATUS");return;}
        if(!strcmp(s,"dry estop")){dryRun.emergencyStop();dryStatus("ESTOP");return;}
        if(!strcmp(s,"dry clear")){dryRun.clearEmergency();dryStatus("ESTOP_CLEARED");return;}
        if(!strcmp(s,"stop")){dryRun.reset();dryStatus("LOCAL_STOP");}
#endif
        if(!strcmp(s,"stop")){consoleStop();}
        else if(!strcmp(s,"status"))benchConsole.printf("armed=%d ch=%u temp_raw=%u camera_state=%u\n",outputs.gate.armed,outputs.gate.channel,temperature,camera.gate.state(outputs.gate));
        else if(!strcmp(s,"inventory")){
            if(!outputs.gate.armed&&!camera.gate.busy())inventory(false,true);else benchConsole.println("REJECT busy");
        }else if(!strncmp(s,"cal ",4)){
            if(outputs.gate.armed||!camera.gate.canArm())benchConsole.println("CAL ERROR busy");
            else if(!calibration.handle(s))benchConsole.println("CAL ERROR syntax");
        }else{
            unsigned long id=0;char extra;
            if(strncmp(s,"capture ",8)==0&&sscanf(s,"capture %lu %c",&id,&extra)==1&&id&&id<=UINT32_MAX){
                if(camera.request(uint32_t(id),outputs.gate.armed))benchConsole.printf("CAM WAIT %lu\n",id);
                else benchConsole.printf("CAM ERROR %lu not_ready_or_busy\n",id);
            }else benchConsole.println("Unknown command");
        }
    }
    if(!outputs.gate.armed)camera.tick();
}
