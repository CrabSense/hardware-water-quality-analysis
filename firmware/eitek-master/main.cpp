#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include "../shared/WaterBus.h"
#include "../shared/EspNowFlow.h"
#include "../shared/EspNowBenchWatchdog.h"
#include "../shared/Inventory.h"
#include "../shared/Integration.h"
#include "../shared/DosingCalibration.h"
#include "../shared/No2Recipe.h"
#include "../shared/No3Recipe.h"
#include "../shared/Nh3Recipe.h"
#include "../shared/AssayOwnership.h"
#include "../shared/SampleEvidence.h"
#include "../shared/BatchPlan.h"
#include "DirtyStore.h"
#include "../shared/GatewayProtocol.h"
#include "../shared/WifiOnboarding.h"

static_assert(!WQ_ENABLE_OUTPUTS || (WQ_FLOW_PHYSICAL && WQ_FLOW_HARDWARE_CONFIRMED), "EITEK relay outputs require verified physical flow");

#ifndef WQ_ENABLE_CLEAN_SUPERVISED
#define WQ_ENABLE_CLEAN_SUPERVISED 0
#endif
#ifndef WQ_ENABLE_BATCH_SUPERVISED
#define WQ_ENABLE_BATCH_SUPERVISED 0
#endif
#include <esp_system.h>
#ifndef WQ_ENABLE_NH3_SUPERVISED
#define WQ_ENABLE_NH3_SUPERVISED 0
#endif
#ifndef WQ_ENABLE_NO3_SUPERVISED
#define WQ_ENABLE_NO3_SUPERVISED 0
#endif
#ifndef WQ_ENABLE_NO2_SUPERVISED
#define WQ_ENABLE_NO2_SUPERVISED 0
#endif
#ifndef WQ_ENABLE_CAL_PULSE
#define WQ_ENABLE_CAL_PULSE 0
#endif
using namespace wq;
Outputs outputs(EITEK_RELAYS,8); WaterBus bus(Serial1); Line cli;
Adafruit_ADS1115 ads; bool adcReady=false;
uint32_t lastPoll=0,lastSample=0,lastGood=0;
bool linked=false;
#if WQ_ESPNOW_FLOW
bool flowSynced=false;
#endif
 uint16_t seq=0,remoteState=0,remoteChannel=0,calMask=0,receiptSeq=0,receiptResult=0;
#if defined(WQ_USB_BENCH)
uint16_t dropMask=0;
#endif
No2Recipe no2;No2Profile no2Profile;
bool no2Issued=false;uint16_t no2Seq=0;uint32_t imageId=0,issuedAt=0;
No3Recipe no3;No3Profile no3Profile;
bool no3Issued=false;uint16_t no3Seq=0;uint32_t no3ImageId=0,no3IssuedAt=0;
Nh3Recipe nh3;Nh3Profile nh3Profile;
bool nh3Issued=false;uint16_t nh3Seq=0;uint32_t nh3ImageId=0,nh3IssuedAt=0;
SampleEvidence nh3Evidence;char nh3SessionId[17]={};
GatewaySequence gwSequence;char gwBoot[17]={};bool gwAccepted=false;
DirtyStore dirtyStore;CleanPlan cleaning;CleanProfile cleanProfiles[3];
bool cleanIssued=false;uint32_t cleanPulseAt=0;
BatchPlan batch;char batchId[17]={};bool batchOptical=false,batchTotalIssued=false;
uint32_t batchTotalMs=0,batchTotalAt=0,routeAt=0;uint8_t routePrompt=0;
int16_t remoteTemp=static_cast<int16_t>(INVALID_TEMP);
float adc1=NAN,adc2=NAN;
#ifndef WQ_ADS_ADDRESS
#define WQ_ADS_ADDRESS 0x48
#endif
// Calibrate end-to-end: ADC pin volts to external terminal/sensor volts.
// Zero slope means UNCALIBRATED, never invent pH/TDS values.
#ifndef WQ_ADC1_SCALE
#define WQ_ADC1_SCALE 0.0f
#endif
#ifndef WQ_ADC2_SCALE
#define WQ_ADC2_SCALE 0.0f
#endif
#ifndef WQ_PH_SLOPE
#define WQ_PH_SLOPE 0.0f
#endif
#ifndef WQ_PH_OFFSET
#define WQ_PH_OFFSET 0.0f
#endif
#ifndef WQ_TDS_FACTOR
#define WQ_TDS_FACTOR 0.0f
#endif
bool transact(uint8_t* req,size_t n,uint8_t* res,size_t& rn,bool dry=false){
    if(!WQ_LINK_ENABLED)return false;
    if(WQ_ESPNOW_READONLY&&req[1]!=3&&!(WQ_ESPNOW_DRYRUN&&dry&&req[1]==16)&&!(WQ_ESPNOW_FLOW&&flowRequest(req,n)))return false;
    bus.discard();bus.send(req,n);
    uint32_t start=millis();
    while(!elapsed(millis(),start,180)){
        outputs.tick(millis());
        rn=bus.receive(res);
        if(rn&&valid(res,rn)&&res[0]==UNIT&&(res[1]==req[1]||((dry||WQ_ESPNOW_FLOW)&&res[1]==uint8_t(req[1]|0x80))))return true;
        delay(1);
    }
    return false;
}
bool poll(){
    uint8_t req[8]={UNIT,3,0,0,0,uint8_t(WQ_FLOW_PHYSICAL?10:8)};uint8_t res[64];size_t n=0;
    if(!transact(req,seal(req,6),res,n)||n!=(WQ_FLOW_PHYSICAL?25:21)||res[2]!=(WQ_FLOW_PHYSICAL?20:16)||word(res+13)!=DOSING_PROTOCOL){
#if WQ_ESPNOW_FLOW
        if(linked&&flowSynced&&(outputs.gate.armed||remoteState==1||remoteState==2)){bus.invalidateSession();flowSynced=false;}
#endif
        linked=false;calMask=0;if(WQ_FLOW_PHYSICAL)adc1=adc2=NAN;return false;}
    if(WQ_FLOW_PHYSICAL){adc1=word(res+19)==0xffff?NAN:word(res+19)/1000.0f;adc2=word(res+21)==0xffff?NAN:word(res+21)/1000.0f;}
    receiptSeq=word(res+15);receiptResult=word(res+17);calMask=word(res+11)&0x7f;remoteState=word(res+3);remoteChannel=word(res+5);remoteTemp=static_cast<int16_t>(word(res+7));
#if defined(WQ_USB_BENCH)
    dropMask=(word(res+11)>>8)&0x7f;
#endif
    #if WQ_ESPNOW_FLOW
    const bool wasSynced=flowSynced;
    flowSynced=(word(res+11)&0x8000)!=0;
    if(wasSynced&&!flowSynced){outputs.stop();linked=false;return false;}
    #endif
    // Fourth register is last accepted sequence. Sync on first connection.
    // In flow mode STOP explicitly establishes the sequence; preserve the
    // master counter across reconnects to avoid reusing capture IDs in one boot.
#if !WQ_ESPNOW_FLOW
    if(!linked)seq=word(res+9);
#endif
    linked=true;lastGood=millis();return true;
}
bool command(uint16_t ch,uint16_t ms){
#if WQ_ESPNOW_FLOW
    if(ch&&(!linked||!flowSynced))return false;
#endif
    uint8_t req[15]={UNIT,16,0,16,0,3,6};
    put(req+7,++seq);put(req+9,ch);put(req+11,ms);
    uint8_t res[64];size_t n=0;
    const bool received=transact(req,seal(req,13),res,n);
    bool ok=received&&n==8&&!memcmp(req,res,6);
#if WQ_FLOW_PHYSICAL
    if(!ok)Serial.printf("FLOW COMMAND FAILED ch=%u seq=%u received=%u length=%u exception=%u\n",unsigned(ch),unsigned(seq),unsigned(received),unsigned(n),unsigned(received&&n==5?res[2]:0));
#endif
    if(!ok){linked=false;outputs.stop();
#if WQ_ESPNOW_FLOW
        flowSynced=false;bus.invalidateSession();
#endif
    }
#if WQ_ESPNOW_FLOW
    else if(ch==0){flowSynced=false;poll();} // ACK alone is not permission; read back the lease and E-stop state.
#endif
    return ok;
}
#if WQ_ESPNOW_DRYRUN
uint16_t drySeq=0,dryLastCh=0,dryLastMs=0;
bool drySynced=false,dryHasLast=false,dryPaused=false;
uint32_t dryAckAt=0,dryPauseAt=0;
bool dryCli(const char* s){
    // Test-only fault injection: pause heartbeat while a recent long simulated pulse is active.
    if(!strcmp(s,"dry pause")){
        if(dryPaused||!linked||!drySynced||!dryHasLast||dryLastCh<1||dryLastCh>7||
           dryLastMs<5000||elapsed(millis(),dryAckAt,1000)){
            benchConsole.println("DRY REJECT pause requires recent long pulse");return true;
        }
        dryPaused=true;dryPauseAt=millis();linked=false;drySynced=false;dryHasLast=false;
        outputs.stop();benchConsole.println("DRY PAUSE heartbeat_ms=3000");return true;
    }
    bool stop=!strcmp(s,"dry stop")||!strcmp(s,"stop");
    bool repeat=!strcmp(s,"dry repeat");
    bool arm=!strcmp(s,"dry arm");
    unsigned ch=0,ms=0;
    bool pulse=parsePulse(s,"dry pulse",ch,ms);
    if(!stop&&!repeat&&!arm&&!pulse){
        if(strncmp(s,"dry ",4))return false;
        benchConsole.println("DRY REJECT syntax: dry stop | dry arm | dry pulse CH MS | dry repeat");return true;
    }
    if(dryPaused||!linked||(!stop&&!drySynced)||(repeat&&!dryHasLast)){
        benchConsole.println("DRY REJECT link/sync; use dry stop on healthy link");return true;
    }
    if(pulse&&(ch<1||ch>7||!ms||ms>MAX_PULSE_MS)){benchConsole.println("DRY REJECT range");return true;}
    const uint16_t id=repeat?drySeq:uint16_t(drySeq+1);
    const uint16_t c=repeat?dryLastCh:arm?CMD_ARM:stop?0:uint16_t(ch);
    const uint16_t d=repeat?dryLastMs:pulse?uint16_t(ms):0;
    uint8_t req[15]={UNIT,16,0,16,0,3,6},res[64];size_t n=0;
    put(req+7,id);put(req+9,c);put(req+11,d);
    bool got=transact(req,seal(req,13),res,n,true);
    if(got&&n==8&&!memcmp(req,res,6)){
        drySeq=id;dryLastCh=c;dryLastMs=d;dryHasLast=true;
        if(!repeat)dryAckAt=millis();
        if(stop)drySynced=true;
        benchConsole.printf("DRY ACK simulated seq=%u ch=%u ms=%u%s\n",unsigned(id),unsigned(c),unsigned(d),repeat?" repeat":"");
    }else if(got&&n==5&&res[1]==0x90){
        benchConsole.printf("DRY REJECT remote seq=%u\n",unsigned(id));
    }else{
        drySynced=false;dryHasLast=false;
        benchConsole.println("DRY TIMEOUT outcome unknown; use dry stop after link recovery");
    }
    return true;
}
#endif
bool flowReady(){
#if WQ_ESPNOW_FLOW
    return flowSynced&&linked&&!elapsed(millis(),lastGood,LINK_LEASE_MS);
#else
    return true;
#endif
}
bool masterArm(uint32_t now){return flowReady()&&outputs.arm(now);}
bool masterPulse(uint8_t ch,uint16_t ms,uint8_t limit,uint32_t now){return flowReady()&&outputs.pulse(ch,ms,limit,now);}
void stopAll(){outputs.stop();if(WQ_COMMAND_LINK)command(0,0);}
// Explicit local/authorized image confirmation may re-establish the STOP
// handshake after camera-only communication loss; never re-arm or retry a pulse.
bool confirmImageLink(){
#if WQ_ESPNOW_FLOW
    if(!linked||elapsed(millis(),lastGood,LINK_LEASE_MS)||remoteState||remoteChannel||outputs.gate.armed)return false;
    if(!flowSynced){
        if(!command(0,0)||!poll()||!flowReady()||remoteState||remoteChannel)return false;
    }
#endif
    return true;
}

// Supervised NO2: one actuator at a time; no unverified hydraulic or optical assumptions.
void no2Fault(const char* reason){
    outputs.stop();no2.fault(millis());no2Issued=false;
    stopAll();benchConsole.printf("NO2 FAULT %s; inspect and recover manually\n",reason);
}
void no2MoveLog(){
    no2Issued=false;benchConsole.printf("NO2 STEP %s\n",stepName(no2.step));
    if(batch.running()){benchConsole.printf("BATCH STEP %s 1 %s; manual confirmation: batch confirm 1\n",batchId,stepName(no2.step));return;}
    if(no2.step==No2Step::ConfirmSample)benchConsole.println("Check all three vials after the shared fill; verify 5 mL in this vial; then no2 confirm");
    if(no2.step==No2Step::Mix1||no2.step==No2Step::Mix2)benchConsole.println("Mix sample manually; then no2 confirm");
    if(no2.step==No2Step::Reaction)benchConsole.println("300 s reaction; ensure independent validated lighting before image");
    if(no2.step==No2Step::Complete){stopAll();benchConsole.println("NO2 COMPLETE supervised sequence only; concentration not computed");}
}
bool no2RemoteIdle(){
    return linked&&!elapsed(millis(),lastGood,LINK_LEASE_MS)&&remoteChannel==0&&remoteState==0;
}
bool no2Preflight(){
    if(!(WQ_ENABLE_NO2_SUPERVISED||WQ_FLOW_SIMULATED)||!WQ_CONTROL_AVAILABLE||!WQ_COMMAND_LINK||!no2Profile.valid()||outputs.gate.armed||!no2RemoteIdle())return false;
#if defined(WQ_USB_BENCH)
    if(no2Profile.drops[0]){
        if((dropMask&3)!=3)return false;
        for(unsigned i=0;i<2;i++)if(!command(CHECK_DROP_BASE+1+i,uint16_t(no2Profile.drops[i])))return false;
        return true;
    }
#endif
    if((calMask&3)!=3)return false;
    // Query exact requested volumes without energising any outputs, before filling.
    if(!command(CHECK_VOLUME_BASE+1,uint16_t(no2Profile.r1Ul)))return false;
    return command(CHECK_VOLUME_BASE+2,uint16_t(no2Profile.r2Ul));
}
void no2Tick(){
    if(!no2.active())return;
    uint32_t now=millis();
    if(no2.step!=No2Step::Image&&(!linked||elapsed(now,lastGood,LINK_LEASE_MS))){no2Fault("link");return;}
    if(no2.confirmationExpired(now)){no2Fault("operator_timeout");return;}
    if(no2.step!=No2Step::Image&&no2.step!=No2Step::Reagent1&&no2.step!=No2Step::Reagent2&&!no2RemoteIdle()){no2Fault("unexpected_remote_state");return;}
    switch(no2.step){
    case No2Step::Sample:case No2Step::Drain:case No2Step::TotalDrain:{
        const uint8_t channel=no2.step==No2Step::Sample?SAMPLE_RELAY:no2.step==No2Step::Drain?3:7;
        const uint32_t duration=channel==SAMPLE_RELAY?no2.profile.sampleMs:channel==3?no2.profile.drainMs:no2.profile.totalDrainMs;
        if(!no2Issued){
            if(!no2RemoteIdle()||outputs.gate.armed){no2Fault("local_interlock");return;}
            if(!masterArm(now)||!masterPulse(channel,uint16_t(duration),8,now)){no2Fault("local_pulse");return;}
            issuedAt=now;no2Issued=true;
        }else if(!outputs.gate.channel){
            if(!outputs.gate.armed||!elapsed(now,issuedAt,duration)){no2Fault("local_interrupted");return;}
            outputs.stop();no2.completePulse(now);no2MoveLog();
        }
        break;}
    case No2Step::Reagent1:case No2Step::Reagent2:{
        const uint8_t pump=no2.step==No2Step::Reagent1?1:2;
        uint16_t amount=uint16_t(pump==1?no2.profile.r1Ul:no2.profile.r2Ul),base=VOLUME_COMMAND_BASE;
#if defined(WQ_USB_BENCH)
        if(no2.profile.drops[0]){base=DROP_COMMAND_BASE;amount=uint16_t(no2.profile.drops[pump-1]);}
#endif
        if(!no2Issued){
            if(!no2RemoteIdle()||outputs.gate.armed||!command(CMD_ARM,0)||!command(base+pump,amount)){
                no2Fault("dose_rejected");return;
            }
            no2Seq=seq;issuedAt=millis();no2Issued=true;
        }else if(receiptSeq==no2Seq&&receiptResult==3){no2Fault("dose_interrupted");}
        else if(receiptSeq==no2Seq&&receiptResult==2&&remoteChannel==0){
            if(!command(0,0)){no2Fault("dose_disarm");return;}
            remoteState=0;no2.completePulse(millis());no2MoveLog();
        }else if(elapsed(now,issuedAt,MAX_PULSE_MS+1500)){no2Fault("dose_timeout");}
        break;}
    case No2Step::Reaction:
        if(!no2RemoteIdle()||outputs.gate.armed){no2Fault("reaction_interlock");return;}
        if(no2.advanceReaction(now))no2MoveLog();
        break;
    case No2Step::Image:
        if(elapsed(now,no2.since,NO2_IMAGE_MS)){no2Fault("image_timeout");return;}
        if(!no2Issued){
            if(!no2RemoteIdle()||outputs.gate.armed||!command(CMD_CAPTURE,0)){no2Fault("capture_rejected");return;}
            imageId=seq?seq:65536u;no2Issued=true;remoteState=STATE_CAMERA_BUSY;
            if(batch.running())benchConsole.printf("BATCH IMAGE {\"batch_id\":\"%s\",\"analyte\":\"NO2\",\"capture_id\":%lu,\"session_id\":\"%s-1\"}\n",batchId,(unsigned long)imageId,batchId);
            benchConsole.printf("NO2 IMAGE %lu; verify decoded JPEG on slave UART, then no2 image %lu\n",(unsigned long)imageId,(unsigned long)imageId);
        }else if(linked&&remoteState==STATE_CAMERA_FAULT){no2Fault("camera_fault");}
        // USB init/teardown may temporarily prevent polling. No load is armed;
        // image confirmation requires a fresh link and disarmed remote state.
        break;
    default:break;
    }
}
bool no2Cli(const char* s){
    uint32_t v[6]={};
    if(!strcmp(s,"no2 status")){
        benchConsole.printf("NO2 %s profile=%u image_id=%lu\n",stepName(no2.step),unsigned(no2Profile.valid()),(unsigned long)imageId);return true;
    }
    if(!strcmp(s,"no2 reset")){
        if(assayBlocked(AssayId::No2,no2,no3,nh3)||no2.active()||outputs.gate.armed||!no2RemoteIdle())benchConsole.println("REJECT busy_or_link");
        else{no2.reset(millis());no2Profile=No2Profile{};imageId=0;benchConsole.println("NO2 RESET; inspect and clean before configuring again");}return true;
    }
#if defined(WQ_USB_BENCH)
    const bool useDrops=parseNumbers(s,"no2 drops",v,6);
#else
    constexpr bool useDrops=false;
#endif
    if(useDrops||parseNumbers(s,"no2 profile",v,6)){
        if(assayBlocked(AssayId::No2,no2,no3,nh3)||no2.step!=No2Step::Idle||outputs.gate.armed||!no2RemoteIdle()){benchConsole.println("REJECT busy_or_link");return true;}
        No2Profile p;p.sourceMs=v[0];p.sampleMs=v[1];p.drainMs=v[4];p.totalDrainMs=v[5];
#if defined(WQ_USB_BENCH)
        if(useDrops){
            for(unsigned i=0;i<2;i++)p.drops[i]=v[i+2];
        }else
#endif
        {p.r1Ul=v[2];p.r2Ul=v[3];}
        if(!p.valid()){no2Profile=No2Profile{};benchConsole.println("REJECT profile");}
        else{no2Profile=p;gwAccepted=true;benchConsole.println("NO2 PROFILE staged RAM only; verify actual sample, drop volumes and drain timings");}
        return true;
    }
    if(!strcmp(s,"no2 start")){
        if(assayBlocked(AssayId::No2,no2,no3,nh3)||no2.step!=No2Step::Idle||!dirtyStore.clean()||!no2Preflight()||!dirtyStore.mark(ALL_VIALS)||!no2.start(no2Profile,millis())){benchConsole.println("REJECT NO2 disabled/profile/calibration/interlock");return true;}
        imageId=0;no2MoveLog();return true;
    }
    if(!strcmp(s,"no2 confirm")){
        if(!no2RemoteIdle()||outputs.gate.armed||!no2.confirm(millis()))benchConsole.println("REJECT confirmation");
        else no2MoveLog();
        return true;
    }
    if(parseNumbers(s,"no2 image",v,1)){
        if(!no2Issued||v[0]!=imageId||!no2RemoteIdle()||outputs.gate.armed||!confirmImageLink()||!no2.imageConfirmed(millis()))benchConsole.println("REJECT image confirmation");
        else no2MoveLog();
        return true;
    }
    return false;
}

// Supervised NO3: one actuator at a time; no unverified hydraulic or optical assumptions.
void no3Fault(const char* reason){
    outputs.stop();no3.fault(millis());no3Issued=false;
    stopAll();benchConsole.printf("NO3 FAULT %s; inspect and recover manually\n",reason);
}
void no3MoveLog(){
    no3Issued=false;benchConsole.printf("NO3 STEP %s\n",stepName(no3.step));
    if(batch.running()){benchConsole.printf("BATCH STEP %s 2 %s; manual confirmation: batch confirm 2\n",batchId,stepName(no3.step));return;}
    if(no3.step==No3Step::ConfirmSample)benchConsole.println("Check all three vials after the shared fill; verify 5 mL in this vial; then no3 confirm");
    if(no3.step==No3Step::Mix1||no3.step==No3Step::Mix2||no3.step==No3Step::Mix3)benchConsole.println("Mix sample manually; then no3 confirm");
    if(no3.step==No3Step::PowderAdd)benchConsole.println("Add 1/3 supplied scoop of powder manually; then no3 confirm to start mixing timer");
    if(no3.step==No3Step::PowderMix)benchConsole.println("Shake manually for 10 seconds; then no3 confirm");
    if(no3.step==No3Step::Reaction)benchConsole.println("120 s reaction; ensure independent validated lighting before image");
    if(no3.step==No3Step::Complete){stopAll();benchConsole.println("NO3 COMPLETE supervised sequence only; concentration not computed");}
}
bool no3RemoteIdle(){
    return linked&&!elapsed(millis(),lastGood,LINK_LEASE_MS)&&remoteChannel==0&&remoteState==0;
}
bool no3Preflight(){
    if(!(WQ_ENABLE_NO3_SUPERVISED||WQ_FLOW_SIMULATED)||!WQ_CONTROL_AVAILABLE||!WQ_COMMAND_LINK||!no3Profile.valid()||outputs.gate.armed||!no3RemoteIdle())return false;
#if defined(WQ_USB_BENCH)
    if(no3Profile.drops[0]){
        if((dropMask&NO3_CAL_MASK)!=NO3_CAL_MASK)return false;
        for(unsigned i=0;i<3;i++)if(!command(CHECK_DROP_BASE+3+i,uint16_t(no3Profile.drops[i])))return false;
        return true;
    }
#endif
    if((calMask&NO3_CAL_MASK)!=NO3_CAL_MASK)return false;
    // Query exact requested volumes without energising any outputs, before filling.
    if(!command(CHECK_VOLUME_BASE+3,uint16_t(no3Profile.r1Ul)))return false;
    if(!command(CHECK_VOLUME_BASE+4,uint16_t(no3Profile.r2Ul)))return false;
    return command(CHECK_VOLUME_BASE+5,uint16_t(no3Profile.r3Ul));
}
void no3Tick(){
    if(!no3.active())return;
    uint32_t now=millis();
    if(no3.step!=No3Step::Image&&(!linked||elapsed(now,lastGood,LINK_LEASE_MS))){no3Fault("link");return;}
    if(no3.confirmationExpired(now)){no3Fault("operator_timeout");return;}
    if(no3.step!=No3Step::Image&&no3.step!=No3Step::Reagent1&&no3.step!=No3Step::Reagent2&&no3.step!=No3Step::Reagent3&&!no3RemoteIdle()){no3Fault("unexpected_remote_state");return;}
    switch(no3.step){
    case No3Step::Sample:case No3Step::Drain:case No3Step::TotalDrain:{
        const uint8_t channel=no3.step==No3Step::Sample?SAMPLE_RELAY:no3.step==No3Step::Drain?4:7;
        const uint32_t duration=channel==SAMPLE_RELAY?no3.profile.sampleMs:channel==4?no3.profile.drainMs:no3.profile.totalDrainMs;
        if(!no3Issued){
            if(!no3RemoteIdle()||outputs.gate.armed){no3Fault("local_interlock");return;}
            if(!masterArm(now)||!masterPulse(channel,uint16_t(duration),8,now)){no3Fault("local_pulse");return;}
            no3IssuedAt=now;no3Issued=true;
        }else if(!outputs.gate.channel){
            if(!outputs.gate.armed||!elapsed(now,no3IssuedAt,duration)){no3Fault("local_interrupted");return;}
            outputs.stop();no3.completePulse(now);no3MoveLog();
        }
        break;}
    case No3Step::Reagent1:case No3Step::Reagent2:case No3Step::Reagent3:{
        const uint8_t pump=no3.step==No3Step::Reagent1?3:no3.step==No3Step::Reagent2?4:5;
        uint16_t amount=uint16_t(pump==3?no3.profile.r1Ul:pump==4?no3.profile.r2Ul:no3.profile.r3Ul),base=VOLUME_COMMAND_BASE;
#if defined(WQ_USB_BENCH)
        if(no3.profile.drops[0]){base=DROP_COMMAND_BASE;amount=uint16_t(no3.profile.drops[pump-3]);}
#endif
        if(!no3Issued){
            if(!no3RemoteIdle()||outputs.gate.armed||!command(CMD_ARM,0)||!command(base+pump,amount)){
                no3Fault("dose_rejected");return;
            }
            no3Seq=seq;no3IssuedAt=millis();no3Issued=true;
        }else if(receiptSeq==no3Seq&&receiptResult==3){no3Fault("dose_interrupted");}
        else if(receiptSeq==no3Seq&&receiptResult==2&&remoteChannel==0){
            if(!command(0,0)){no3Fault("dose_disarm");return;}
            remoteState=0;no3.completePulse(millis());no3MoveLog();
        }else if(elapsed(now,no3IssuedAt,MAX_PULSE_MS+1500)){no3Fault("dose_timeout");}
        break;}
    case No3Step::Reaction:
        if(!no3RemoteIdle()||outputs.gate.armed){no3Fault("reaction_interlock");return;}
        if(no3.advanceReaction(now))no3MoveLog();
        break;
    case No3Step::Image:
        if(elapsed(now,no3.since,NO3_IMAGE_MS)){no3Fault("image_timeout");return;}
        if(!no3Issued){
            if(!no3RemoteIdle()||outputs.gate.armed||!command(CMD_CAPTURE,0)){no3Fault("capture_rejected");return;}
            no3ImageId=seq?seq:65536u;no3Issued=true;remoteState=STATE_CAMERA_BUSY;
            if(batch.running())benchConsole.printf("BATCH IMAGE {\"batch_id\":\"%s\",\"analyte\":\"NO3\",\"capture_id\":%lu,\"session_id\":\"%s-2\"}\n",batchId,(unsigned long)no3ImageId,batchId);
            benchConsole.printf("NO3 IMAGE %lu; verify decoded JPEG on slave UART, then no3 image %lu\n",(unsigned long)no3ImageId,(unsigned long)no3ImageId);
        }else if(linked&&remoteState==STATE_CAMERA_FAULT){no3Fault("camera_fault");}
        // USB init/teardown may temporarily prevent polling. No load is armed;
        // image confirmation requires a fresh link and disarmed remote state.
        break;
    default:break;
    }
}
bool no3Cli(const char* s){
    uint32_t v[7]={};
    if(!strcmp(s,"no3 status")){
        benchConsole.printf("NO3 %s profile=%u image_id=%lu\n",stepName(no3.step),unsigned(no3Profile.valid()),(unsigned long)no3ImageId);return true;
    }
    if(!strcmp(s,"no3 reset")){
        if(assayBlocked(AssayId::No3,no2,no3,nh3)||no3.active()||outputs.gate.armed||!no3RemoteIdle())benchConsole.println("REJECT busy_or_link");
        else{no3.reset(millis());no3Profile=No3Profile{};no3ImageId=0;benchConsole.println("NO3 RESET; inspect and clean before configuring again");}return true;
    }
#if defined(WQ_USB_BENCH)
    const bool useDrops=parseNumbers(s,"no3 drops",v,7);
#else
    constexpr bool useDrops=false;
#endif
    if(useDrops||parseNumbers(s,"no3 profile",v,7)){
        if(assayBlocked(AssayId::No3,no2,no3,nh3)||no3.step!=No3Step::Idle||outputs.gate.armed||!no3RemoteIdle()){benchConsole.println("REJECT busy_or_link");return true;}
        No3Profile p;p.sourceMs=v[0];p.sampleMs=v[1];p.drainMs=v[5];p.totalDrainMs=v[6];
#if defined(WQ_USB_BENCH)
        if(useDrops){
            for(unsigned i=0;i<3;i++)p.drops[i]=v[i+2];
        }else
#endif
        {p.r1Ul=v[2];p.r2Ul=v[3];p.r3Ul=v[4];}
        if(!p.valid()){no3Profile=No3Profile{};benchConsole.println("REJECT profile");}
        else{no3Profile=p;gwAccepted=true;benchConsole.println("NO3 PROFILE staged RAM only; verify actual sample, drop volumes and drain timings");}
        return true;
    }
    if(!strcmp(s,"no3 start")){
        if(assayBlocked(AssayId::No3,no2,no3,nh3)||no3.step!=No3Step::Idle||!dirtyStore.clean()||!no3Preflight()||!dirtyStore.mark(ALL_VIALS)||!no3.start(no3Profile,millis())){benchConsole.println("REJECT NO3 disabled/profile/calibration/interlock");return true;}
        no3ImageId=0;no3MoveLog();return true;
    }
    if(!strcmp(s,"no3 confirm")){
        if(!no3RemoteIdle()||outputs.gate.armed||!no3.confirm(millis()))benchConsole.println("REJECT confirmation");
        else no3MoveLog();
        return true;
    }
    if(parseNumbers(s,"no3 image",v,1)){
        if(!no3Issued||v[0]!=no3ImageId||!no3RemoteIdle()||outputs.gate.armed||!confirmImageLink()||!no3.imageConfirmed(millis()))benchConsole.println("REJECT image confirmation");
        else no3MoveLog();
        return true;
    }
    return false;
}

bool nh3RemoteIdle();
// Snapshot once at end of sample pulse, before reagents and before operator confirmation.
// No UTC clock and no verified sensor-to-vial hydraulic synchronization at this layer.
void nh3NewSession(){
    snprintf(nh3SessionId,sizeof(nh3SessionId),"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
    nh3Evidence=SampleEvidence{};
}
float nh3ReadPh(){
    if(WQ_FLOW_PHYSICAL){if(!poll()||!isfinite(adc1)||WQ_ADC1_SCALE<=0||WQ_PH_SLOPE==0)return NAN;return adc1*WQ_ADC1_SCALE*WQ_PH_SLOPE+WQ_PH_OFFSET;}
    if(!adcReady||WQ_ADC1_SCALE<=0||WQ_PH_SLOPE==0)return NAN;
    Wire.beginTransmission(WQ_ADS_ADDRESS);if(Wire.endTransmission()!=0)return NAN;
    ads.startADCReading(ADS1X15_REG_CONFIG_MUX_SINGLE_0,false);
    uint32_t start=millis();
    while(!ads.conversionComplete()){if(elapsed(millis(),start,40))return NAN;delay(1);}
    float v=ads.computeVolts(ads.getLastConversionResults());
    return v*WQ_ADC1_SCALE*WQ_PH_SLOPE+WQ_PH_OFFSET;
}
void nh3EmitEvidence(){
    if(!nh3Evidence.recorded)return;
    const auto& e=nh3Evidence;
    benchConsole.printf("NH3 SAMPLE {\"session_id\":\"%s\",\"sample_uptime_ms\":%lu,\"ph_observed_uptime_ms\":%lu,\"ph\":",
        nh3SessionId,(unsigned long)e.sampleMs,(unsigned long)e.phObservedMs);
    if(e.phValid)benchConsole.printf("%.3f",e.ph);else benchConsole.print("null");
    benchConsole.printf(",\"temperature_observed_uptime_ms\":%lu,\"temperature_c\":",(unsigned long)e.tempObservedMs);
    if(e.tempValid)benchConsole.printf("%.2f",e.tempCenti/100.0f);else benchConsole.print("null");
    benchConsole.printf(",\"temperature_register_max_age_ms\":%lu,\"sensor_vial_alignment_verified\":false,\"clock\":\"boot_uptime\",\"salinity_ppt\":null}\n",(unsigned long)TEMP_REGISTER_MAX_AGE_MS);
}
bool nh3Snapshot(uint32_t sampleAt){
    // Called only after disarming local outputs and before any reagent command.
    if(outputs.gate.armed||!nh3RemoteIdle())return false;
    float ph=nh3ReadPh();uint32_t phAt=millis();
    bool ok=poll();uint32_t tempAt=millis();
    nh3Evidence.record(sampleAt,phAt,ph,WQ_ADC1_SCALE>0&&WQ_PH_SLOPE!=0,tempAt,remoteTemp,ok);
    nh3EmitEvidence();
    return ok&&nh3RemoteIdle();
}

// Supervised NH3: one actuator at a time; no unverified hydraulic or optical assumptions.
void nh3Fault(const char* reason){
    outputs.stop();nh3.fault(millis());nh3Issued=false;
    stopAll();benchConsole.printf("NH3 FAULT %s; inspect and recover manually\n",reason);
}
void nh3MoveLog(){
    nh3Issued=false;benchConsole.printf("NH3 STEP %s\n",stepName(nh3.step));
    if(batch.running()){benchConsole.printf("BATCH STEP %s 3 %s; manual confirmation: batch confirm 3\n",batchId,stepName(nh3.step));return;}
    if(nh3.step==Nh3Step::ConfirmSample)benchConsole.println("Check all three vials after the shared fill; verify 5 mL in this vial; then nh3 confirm");
    if(nh3.step==Nh3Step::Mix1||nh3.step==Nh3Step::Mix2)benchConsole.println("Mix sample manually; then nh3 confirm");
    if(nh3.step==Nh3Step::Reaction)benchConsole.println("600 s reaction; ensure independent validated lighting before image");
    if(nh3.step==Nh3Step::Complete){stopAll();benchConsole.println("NH3 COMPLETE supervised sequence only; concentration not computed");}
}
bool nh3RemoteIdle(){
    return linked&&!elapsed(millis(),lastGood,LINK_LEASE_MS)&&remoteChannel==0&&remoteState==0;
}
bool nh3Preflight(){
    if(!(WQ_ENABLE_NH3_SUPERVISED||WQ_FLOW_SIMULATED)||!WQ_CONTROL_AVAILABLE||!WQ_COMMAND_LINK||!nh3Profile.valid()||outputs.gate.armed||!nh3RemoteIdle())return false;
#if defined(WQ_USB_BENCH)
    if(nh3Profile.drops[0]){
        if((dropMask&NH3_CAL_MASK)!=NH3_CAL_MASK)return false;
        for(unsigned i=0;i<2;i++)if(!command(CHECK_DROP_BASE+6+i,uint16_t(nh3Profile.drops[i])))return false;
        return true;
    }
#endif
    if((calMask&NH3_CAL_MASK)!=NH3_CAL_MASK)return false;
    // Query exact requested volumes without energising any outputs, before filling.
    if(!command(CHECK_VOLUME_BASE+6,uint16_t(nh3Profile.r1Ul)))return false;
    return command(CHECK_VOLUME_BASE+7,uint16_t(nh3Profile.r2Ul));
}
void nh3Tick(){
    if(!nh3.active())return;
    uint32_t now=millis();
    if(nh3.step!=Nh3Step::Image&&(!linked||elapsed(now,lastGood,LINK_LEASE_MS))){nh3Fault("link");return;}
    if(nh3.confirmationExpired(now)){nh3Fault("operator_timeout");return;}
    if(nh3.step!=Nh3Step::Image&&nh3.step!=Nh3Step::Reagent1&&nh3.step!=Nh3Step::Reagent2&&!nh3RemoteIdle()){nh3Fault("unexpected_remote_state");return;}
    switch(nh3.step){
    case Nh3Step::Sample:case Nh3Step::Drain:case Nh3Step::TotalDrain:{
        const uint8_t channel=nh3LocalChannel(nh3.step);
        const uint32_t duration=channel==SAMPLE_RELAY?nh3.profile.sampleMs:channel==5?nh3.profile.drainMs:nh3.profile.totalDrainMs;
        if(!nh3Issued){
            if(!nh3RemoteIdle()||outputs.gate.armed){nh3Fault("local_interlock");return;}
            if(!masterArm(now)||!masterPulse(channel,uint16_t(duration),8,now)){nh3Fault("local_pulse");return;}
            nh3IssuedAt=now;nh3Issued=true;
        }else if(!outputs.gate.channel){
            if(!outputs.gate.armed||!elapsed(now,nh3IssuedAt,duration)){nh3Fault("local_interrupted");return;}
            outputs.stop();
            if(nh3.step==Nh3Step::Sample&&!nh3Snapshot(now)){nh3Fault("sample_snapshot_interlock");return;}
            nh3.completePulse(millis());nh3MoveLog();
        }
        break;}
    case Nh3Step::Reagent1:case Nh3Step::Reagent2:{
        const uint8_t pump=nh3Pump(nh3.step);
        uint16_t amount=uint16_t(pump==6?nh3.profile.r1Ul:nh3.profile.r2Ul),base=VOLUME_COMMAND_BASE;
#if defined(WQ_USB_BENCH)
        if(nh3.profile.drops[0]){base=DROP_COMMAND_BASE;amount=uint16_t(nh3.profile.drops[pump-6]);}
#endif
        if(!nh3Issued){
            if(!nh3RemoteIdle()||outputs.gate.armed||!command(CMD_ARM,0)||!command(base+pump,amount)){
                nh3Fault("dose_rejected");return;
            }
            nh3Seq=seq;nh3IssuedAt=millis();nh3Issued=true;
        }else if(receiptSeq==nh3Seq&&receiptResult==3){nh3Fault("dose_interrupted");}
        else if(receiptSeq==nh3Seq&&receiptResult==2&&remoteChannel==0){
            if(!command(0,0)){nh3Fault("dose_disarm");return;}
            remoteState=0;nh3.completePulse(millis());nh3MoveLog();
        }else if(elapsed(now,nh3IssuedAt,MAX_PULSE_MS+1500)){nh3Fault("dose_timeout");}
        break;}
    case Nh3Step::Reaction:
        if(!nh3RemoteIdle()||outputs.gate.armed){nh3Fault("reaction_interlock");return;}
        if(nh3.advanceReaction(now))nh3MoveLog();
        break;
    case Nh3Step::Image:
        if(elapsed(now,nh3.since,NH3_IMAGE_MS)){nh3Fault("image_timeout");return;}
        if(!nh3Issued){
            if(!nh3RemoteIdle()||outputs.gate.armed||!command(CMD_CAPTURE,0)){nh3Fault("capture_rejected");return;}
            nh3ImageId=seq?seq:65536u;nh3Issued=true;remoteState=STATE_CAMERA_BUSY;
            if(batch.running())benchConsole.printf("BATCH IMAGE {\"batch_id\":\"%s\",\"analyte\":\"NH3\",\"capture_id\":%lu,\"session_id\":\"%s\"}\n",batchId,(unsigned long)nh3ImageId,nh3SessionId);
            benchConsole.printf("NH3 IMAGE %lu; verify decoded JPEG on slave UART, then nh3 image %lu\n",(unsigned long)nh3ImageId,(unsigned long)nh3ImageId);
            benchConsole.printf("NH3 IMAGE_LINK {\"session_id\":\"%s\",\"capture_id\":%lu,\"requested_uptime_ms\":%lu,\"reaction_finished_uptime_ms\":%lu}\n",
                nh3SessionId,(unsigned long)nh3ImageId,(unsigned long)millis(),(unsigned long)nh3.since);
        }else if(linked&&remoteState==STATE_CAMERA_FAULT){nh3Fault("camera_fault");}
        // USB init/teardown may temporarily prevent polling. No load is armed;
        // image confirmation requires a fresh link and disarmed remote state.
        break;
    default:break;
    }
}
bool nh3Cli(const char* s){
    uint32_t v[6]={};
    if(!strcmp(s,"nh3 evidence")){
        if(outputs.gate.channel||remoteChannel||!nh3Evidence.recorded)benchConsole.println("REJECT evidence_not_available_or_busy");else nh3EmitEvidence();return true;
    }
    if(!strcmp(s,"nh3 status")){
        benchConsole.printf("NH3 %s profile=%u image_id=%lu\n",stepName(nh3.step),unsigned(nh3Profile.valid()),(unsigned long)nh3ImageId);return true;
    }
    if(!strcmp(s,"nh3 reset")){
        if(assayBlocked(AssayId::Nh3,no2,no3,nh3)||nh3.active()||outputs.gate.armed||!nh3RemoteIdle())benchConsole.println("REJECT busy_or_link");
        else{nh3.reset(millis());nh3Profile=Nh3Profile{};nh3ImageId=0;nh3Evidence=SampleEvidence{};nh3SessionId[0]=0;benchConsole.println("NH3 RESET; inspect and clean before configuring again");}return true;
    }
#if defined(WQ_USB_BENCH)
    const bool useDrops=parseNumbers(s,"nh3 drops",v,6);
#else
    constexpr bool useDrops=false;
#endif
    if(useDrops||parseNumbers(s,"nh3 profile",v,6)){
        if(assayBlocked(AssayId::Nh3,no2,no3,nh3)||nh3.step!=Nh3Step::Idle||outputs.gate.armed||!nh3RemoteIdle()){benchConsole.println("REJECT busy_or_link");return true;}
        Nh3Profile p;p.sourceMs=v[0];p.sampleMs=v[1];p.drainMs=v[4];p.totalDrainMs=v[5];
#if defined(WQ_USB_BENCH)
        if(useDrops){
            for(unsigned i=0;i<2;i++)p.drops[i]=v[i+2];
        }else
#endif
        {p.r1Ul=v[2];p.r2Ul=v[3];}
        if(!p.valid()){nh3Profile=Nh3Profile{};benchConsole.println("REJECT profile");}
        else{nh3Profile=p;gwAccepted=true;benchConsole.println("NH3 PROFILE staged RAM only; verify actual sample, drop volumes and drain timings");}
        return true;
    }
    if(!strcmp(s,"nh3 start")){
        if(assayBlocked(AssayId::Nh3,no2,no3,nh3)||nh3.step!=Nh3Step::Idle||!dirtyStore.clean()||!nh3Preflight()||!dirtyStore.mark(ALL_VIALS)||!nh3.start(nh3Profile,millis())){benchConsole.println("REJECT NH3 disabled/profile/calibration/interlock");return true;}
        nh3ImageId=0;nh3NewSession();nh3MoveLog();return true;
    }
    if(!strcmp(s,"nh3 confirm")){
        if(!nh3RemoteIdle()||outputs.gate.armed||!nh3.confirm(millis()))benchConsole.println("REJECT confirmation");
        else nh3MoveLog();
        return true;
    }
    if(parseNumbers(s,"nh3 image",v,1)){
        if(!nh3Issued||v[0]!=nh3ImageId||!nh3RemoteIdle()||outputs.gate.armed||!confirmImageLink()||!nh3.imageConfirmed(millis()))benchConsole.println("REJECT image confirmation");
        else nh3MoveLog();
        return true;
    }
    return false;
}



const char* batchName(uint8_t id){return id==1?"NO2":id==2?"NO3":id==3?"NH3":"none";}
const char* batchStep(uint8_t id){return id==1?stepName(no2.step):id==2?stepName(no3.step):stepName(nh3.step);}
bool batchRecipeFault(uint8_t id){return id==1?no2.step==No2Step::Fault:id==2?no3.step==No3Step::Fault:nh3.step==Nh3Step::Fault;}
bool batchReaction(uint8_t id){return id==1?no2.step==No2Step::Reaction:id==2?no3.step==No3Step::Reaction:nh3.step==Nh3Step::Reaction;}
bool batchTotalStep(uint8_t id){return id==1?no2.step==No2Step::TotalDrain:id==2?no3.step==No3Step::TotalDrain:nh3.step==Nh3Step::TotalDrain;}
bool batchImageIssued(uint8_t id){return id==1?no2Issued:id==2?no3Issued:nh3Issued;}
uint32_t batchCaptureId(uint8_t id){return id==1?imageId:id==2?no3ImageId:nh3ImageId;}
void batchRunTick(uint8_t id){if(id==1)no2Tick();else if(id==2)no3Tick();else if(id==3)nh3Tick();}
bool batchIdleRemote(){return linked&&!elapsed(millis(),lastGood,LINK_LEASE_MS)&&remoteState==0&&!remoteChannel&&!outputs.gate.armed;}
void batchStatus(){
    benchConsole.printf("BATCH STATUS {\"batch_id\":\"%s\",\"state\":%u,\"mask\":%u,\"work\":%u,\"owner\":%u,\"started\":%u,\"reacting\":%u,\"imaged\":%u,\"drained\":%u,\"route_pending\":%u,\"no2\":\"%s\",\"no3\":\"%s\",\"nh3\":\"%s\"}\n",
        batchId,unsigned(batch.state),unsigned(batch.mask),unsigned(batch.work),unsigned(batch.owner),unsigned(batch.started),unsigned(batch.reacting),unsigned(batch.imaged),unsigned(batch.drained),unsigned(routePrompt),batchStep(1),batchStep(2),batchStep(3));
}
void batchFault(const char* why){
    outputs.stop();batch.fault();routePrompt=0;batchOptical=false;
    const uint32_t now=millis();
    if(no2.active())no2.fault(now);
    if(no3.active())no3.fault(now);
    if(nh3.active())nh3.fault(now);
    no2Issued=no3Issued=nh3Issued=false;
    stopAll();benchConsole.printf("BATCH FAULT %s %s; no automatic retry or drain\n",batchId,why);batchStatus();
}
bool batchStart(uint32_t mask,bool scheduled){
    if(!(WQ_ENABLE_BATCH_SUPERVISED||WQ_FLOW_SIMULATED)||mask<1||mask>7||(scheduled&&mask!=7)||batch.held()
        ||assayBlocked(AssayId::None,no2,no3,nh3)||!batchIdleRemote()
        ||!WQ_CONTROL_AVAILABLE||!WQ_COMMAND_LINK||!dirtyStore.clean())return false;
    const uint8_t need=batchRequiredCal(uint8_t(mask));
#if defined(WQ_USB_BENCH)
    const uint8_t counted=uint8_t((no2Profile.drops[0]?3:0)|(no3Profile.drops[0]?NO3_CAL_MASK:0)|(nh3Profile.drops[0]?NH3_CAL_MASK:0));
    if((((dropMask&counted)|(calMask&~counted))&need)!=need)return false;
#else
    if((calMask&need)!=need)return false;
#endif
    uint32_t total=0,sample=0;
    auto sharedTiming=[&](uint32_t fill,uint32_t drain){
        if(sample&&(sample!=fill||total!=drain))return false;
        sample=fill;total=drain;return true;
    };
    if(mask&1){if(!(WQ_ENABLE_NO2_SUPERVISED||WQ_FLOW_SIMULATED)||!no2Profile.valid()||!sharedTiming(no2Profile.sampleMs,no2Profile.totalDrainMs))return false;}
    if(mask&2){if(!(WQ_ENABLE_NO3_SUPERVISED||WQ_FLOW_SIMULATED)||!no3Profile.valid()||!sharedTiming(no3Profile.sampleMs,no3Profile.totalDrainMs))return false;}
    if(mask&4){if(!(WQ_ENABLE_NH3_SUPERVISED||WQ_FLOW_SIMULATED)||!nh3Profile.valid()||!sharedTiming(nh3Profile.sampleMs,nh3Profile.totalDrainMs))return false;}
    if((mask&1)&&!no2Preflight())return false;
    if((mask&2)&&!no3Preflight())return false;
    if((mask&4)&&!nh3Preflight())return false;
    if(!dirtyStore.mark(ALL_VIALS)||!batch.start(uint8_t(mask),scheduled,millis()))return false;
    snprintf(batchId,sizeof(batchId),"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
    batchTotalMs=total;batchTotalIssued=false;routePrompt=0;batchOptical=false;
    benchConsole.printf("BATCH START %s mode=%s mask=%lu\n",batchId,scheduled?"scheduled":"manual",(unsigned long)mask);batchStatus();return true;
}
bool batchBeginPrep(uint8_t id){
    if(elapsed(millis(),batch.since,BATCH_LIMIT_MS)||routePrompt!=id||elapsed(millis(),routeAt,120000)||!batchIdleRemote()||!batch.beginPrep(id,millis()))return false;
    const bool prefilled=batch.sampleInVials();
    routePrompt=0;bool ok=false;uint32_t now=millis();
    if(id==1){ok=no2.start(no2Profile,now,prefilled);imageId=0;no2MoveLog();}
    else if(id==2){ok=no3.start(no3Profile,now,prefilled);no3ImageId=0;no3MoveLog();}
    else if(id==3){ok=nh3.start(nh3Profile,now,prefilled);nh3ImageId=0;nh3NewSession();nh3MoveLog();}
    if(!ok){batchFault("recipe_start");return false;}
    benchConsole.printf("BATCH SESSION {\"batch_id\":\"%s\",\"analyte\":\"%s\",\"session_id\":\"",batchId,batchName(id));
    if(id==3)benchConsole.print(nh3SessionId);else benchConsole.printf("%s-%u",batchId,unsigned(id));
    benchConsole.println("\"}");return true;
}
bool batchConfirm(uint8_t id){
    if(batch.work!=BatchWork::Prep||batch.owner!=id||!batchIdleRemote())return false;
    if(elapsed(millis(),batch.since,BATCH_LIMIT_MS)){batchFault("batch_timeout");return false;}
    uint32_t now=millis();
    if(elapsed(now,batch.workAt,BATCH_PREP_MS)||batch.due(now)){batchFault("prep_deadline");return false;}
    bool ok=id==1?no2.confirm(now):id==2?no3.confirm(now):nh3.confirm(now);
    if(!ok)return false;
    if(id==1)no2MoveLog();else if(id==2)no3MoveLog();else nh3MoveLog();
    if(batchReaction(id)){
        if(!batch.endPrep(now)){batchFault("reaction_deadline_conflict");return false;}
        benchConsole.printf("BATCH REACTION %s %u start=%lu duration=%lu\n",batchId,unsigned(id),(unsigned long)now,(unsigned long)batchReactionMs(id));batchStatus();
    }
    return true;
}
bool batchConfirmImage(uint8_t id,uint32_t capture){
    if(batch.work!=BatchWork::Image||batch.owner!=id||!batchOptical||!batchImageIssued(id)
        ||capture!=batchCaptureId(id)||!batchIdleRemote()||!batch.canEndImage(millis())||!confirmImageLink())return false;
    const uint32_t now=millis();
    if(!batch.canEndImage(now))return false;
    bool ok=id==1?no2.imageConfirmed(now):id==2?no3.imageConfirmed(now):nh3.imageConfirmed(now);
    if(!ok)return false;
    if(id==1)no2MoveLog();else if(id==2)no3MoveLog();else nh3MoveLog();
    batchOptical=false;if(!batch.endImage(now)){batchFault("image_transition");return false;}batchStatus();return true;
}
void batchTick(){
    if(!batch.running())return;
    uint32_t now=millis();
    if(elapsed(now,batch.since,BATCH_LIMIT_MS)){batchFault("batch_timeout");return;}
    if(batch.work!=BatchWork::Image&&(!linked||elapsed(now,lastGood,LINK_LEASE_MS))){batchFault("link");return;}
    if(batch.work==BatchWork::Prep){
        if(elapsed(now,batch.workAt,BATCH_PREP_MS)||batch.due(now)){batchFault("prep_deadline");return;}
        const uint8_t id=batch.owner;batchRunTick(id);
        if(batchRecipeFault(id))batchFault("recipe_fault");
        return;
    }
    if(batch.work==BatchWork::Image){
        const uint8_t id=batch.owner;
        if(elapsed(now,batch.workAt,BATCH_IMAGE_MS)){batchFault("image_timeout");return;}
        for(uint8_t i=1;i<=3;++i)if(i!=id&&batch.remaining(i,now)==0){batchFault("camera_deadline_conflict");return;}
        if(!batchImageIssued(id)){
            if(!batch.dispatchAllowed(now)){batchFault("image_dispatch_late");return;}
            if(!batchIdleRemote()){batchFault("image_interlock");return;}
            if(!batchOptical)return;
        }
        batchRunTick(id);
        if(batchRecipeFault(id))batchFault("camera_fault");
        return;
    }
    if(batch.work==BatchWork::Drain){
        const uint8_t id=batch.owner;batchRunTick(id);
        if(batchRecipeFault(id)){batchFault("drain_fault");return;}
        if(batchTotalStep(id)){
            // The shared OUT7 must run once, after all selected vial drains.
            if(id==1)no2.move(No2Step::Complete,millis());
            else if(id==2)no3.move(No3Step::Complete,millis());
            else nh3.move(Nh3Step::Complete,millis());
            batch.endDrain();batchStatus();
        }
        return;
    }
    if(batch.work==BatchWork::Total){
        if(!linked||remoteState||remoteChannel){batchFault("total_interlock");return;}
        if(!batchTotalIssued){
            if(!batchIdleRemote()||!masterArm(now)||!masterPulse(7,uint16_t(batchTotalMs),8,now)){batchFault("total_start");return;}
            batchTotalAt=now;batchTotalIssued=true;
        }else if(!outputs.gate.channel){
            if(!outputs.gate.armed||!elapsed(now,batchTotalAt,batchTotalMs)){batchFault("total_interrupted");return;}
            outputs.stop();batch.finish();benchConsole.printf("BATCH COMPLETE %s; clean before reset\n",batchId);batchStatus();
        }
        return;
    }
    if(!batchIdleRemote()){batchFault("idle_interlock");return;}
    const uint8_t due=batch.due(now);
    if(due){
        routePrompt=0;batchOptical=false;
        if(!batch.beginImage(due,now)){batchFault("image_dispatch_late");return;}
        bool ok=due==1?no2.advanceReaction(now):due==2?no3.advanceReaction(now):nh3.advanceReaction(now);
        if(!ok){batchFault("reaction_state");return;}
        if(due==1)no2MoveLog();else if(due==2)no3MoveLog();else nh3MoveLog();
        benchConsole.printf("BATCH OPTICAL %s %u; position camera and confirm batch optical %u\n",batchId,unsigned(due),unsigned(due));return;
    }
    if(batch.imaged==batch.mask){
        const uint8_t drain=batch.nextDrain();
        if(drain){if(!batch.beginDrain(drain,now))batchFault("drain_state");}
        else if(!batch.beginTotal(now))batchFault("total_state");
        return;
    }
    const uint8_t next=batch.nextPrep();
    if(next&&batch.canPrep(next,now)){
        if(routePrompt!=next){routePrompt=next;routeAt=now;benchConsole.printf("BATCH ROUTE %s %u; check all vials and confirm batch route %u\n",batchId,unsigned(next),unsigned(next));}
        else if(elapsed(now,routeAt,120000)){batchFault("route_timeout");}
    }else if(routePrompt){routePrompt=0;batchStatus();}
}
bool batchCli(const char* cmd){
    uint32_t args[2]={};
    if(!strcmp(cmd,"batch status")){batchStatus();return true;}
    if(!strcmp(cmd,"batch start scheduled")){
        gwAccepted=batchStart(7,true);benchConsole.println(gwAccepted?"BATCH ACCEPTED supervised scheduled request":"REJECT batch preflight");return true;
    }
    if(parseNumbers(cmd,"batch start manual",args,1)){
        gwAccepted=batchStart(args[0],false);benchConsole.println(gwAccepted?"BATCH ACCEPTED supervised manual request":"REJECT batch preflight");return true;
    }
    if(!strcmp(cmd,"batch reset")){
        if(!batch.held()||batch.running()||!batchIdleRemote()){benchConsole.println("REJECT batch reset");return true;}
        no2.reset(millis());no3.reset(millis());nh3.reset(millis());
        no2Profile=No2Profile{};no3Profile=No3Profile{};nh3Profile=Nh3Profile{};
        nh3Evidence=SampleEvidence{};nh3SessionId[0]=0;imageId=no3ImageId=nh3ImageId=0;
        batch.reset();batchId[0]=0;routePrompt=0;gwAccepted=true;benchConsole.println("BATCH RESET; operator confirms physical recovery and cleaning");return true;
    }
    if(!batch.held())return false;
    if(!strcmp(cmd,"stop")||!strcmp(cmd,"batch stop")){
        if(batch.running())batchFault("operator_stop");else stopAll();return true;
    }
    if(parseNumbers(cmd,"batch route",args,1)){
        gwAccepted=args[0]>=1&&args[0]<=3&&batchBeginPrep(uint8_t(args[0]));benchConsole.println(gwAccepted?"BATCH ROUTE ACCEPTED":"REJECT route");return true;
    }
    if(parseNumbers(cmd,"batch confirm",args,1)){
        gwAccepted=args[0]>=1&&args[0]<=3&&batchConfirm(uint8_t(args[0]));benchConsole.println(gwAccepted?"BATCH CONFIRMED":"REJECT confirmation");return true;
    }
    if(parseNumbers(cmd,"batch optical",args,1)){
        if(args[0]==batch.owner&&!batchOptical&&batchIdleRemote()&&batch.dispatchAllowed(millis())){
            batchOptical=true;gwAccepted=true;benchConsole.println("BATCH OPTICAL ACCEPTED");
        }else benchConsole.println("REJECT optical");
        return true;
    }
    if(parseNumbers(cmd,"batch image",args,2)){
        gwAccepted=args[0]>=1&&args[0]<=3&&batchConfirmImage(uint8_t(args[0]),args[1]);benchConsole.println(gwAccepted?"BATCH IMAGE CONFIRMED":"REJECT image");return true;
    }
    if(!strcmp(cmd,"nh3 evidence")&&!outputs.gate.armed&&!remoteChannel){nh3EmitEvidence();return true;}
    benchConsole.println("REJECT batch owns controls; use batch status/route/confirm/optical/image/stop/reset");return true;
}


bool cleanIdleRemote(){return batchIdleRemote();}
bool assayRunning(){return batch.running()||no2.active()||no3.active()||nh3.active();}
void cleanStatus(){
    benchConsole.printf("CLEAN STATUS {\"step\":\"%s\",\"dirty_mask\":%u,\"selected_mask\":%u,\"verified_mask\":%u,\"vial\":%u,\"cycle\":%u,\"storage_ok\":%s,\"ready_for_assay\":%s}\n",
        cleanStepName(cleaning.step),unsigned(dirtyStore.mask()),unsigned(cleaning.mask),unsigned(cleaning.verified),unsigned(cleaning.owner),unsigned(cleaning.cycle),
        dirtyStore.healthy()?"true":"false",(dirtyStore.clean()&&!cleaning.active()&&cleaning.step!=CleanStep::Fault&&!assayRunning()&&!batch.held()&&!assayBlocked(AssayId::None,no2,no3,nh3)&&cleanIdleRemote())?"true":"false");
}
void cleanMoveLog(){
    cleanIssued=false;cleanStatus();
    if(cleaning.step==CleanStep::Route)benchConsole.printf("CLEAN ROUTE %u; check waste path, %u mL/vial per pass, 60 s soak, second pass Y3-Y6 together: clean route %u\n",unsigned(cleaning.owner),unsigned(CLEAN_ML_PER_VIAL),unsigned(cleaning.owner));
    if(cleaning.step==CleanStep::Verify)benchConsole.printf("CLEAN VERIFY %u; inspect empty vial and verify rinse procedure, then clean verify %u\n",unsigned(cleaning.owner),unsigned(cleaning.owner));
}
void cleanFault(const char* reason){
    outputs.stop();cleaning.fault(millis());cleanIssued=false;stopAll();
    benchConsole.printf("CLEAN FAULT %s; dirty mask retained; inspect manually before clean reset\n",reason);cleanStatus();
}
void cleanTick(){
    if(!cleaning.active())return;
    const uint32_t now=millis();
    if(cleaning.expired(now)){cleanFault("timeout");return;}
    if(!linked||!flowReady()||elapsed(now,lastGood,LINK_LEASE_MS)||remoteState||remoteChannel||!dirtyStore.healthy()){cleanFault("interlock");return;}
    const uint8_t channel=cleaning.channel();
    const bool flushing=cleaning.flushing();
    if(channel||flushing){
        if(!cleanIssued){
            if(!channel||!cleanIdleRemote()||!masterArm(now)){cleanFault("pulse_rejected");return;}
            const auto& p=cleaning.profiles;
            const bool issued=flushing
                ?outputs.rinse(p[0].fillMs,p[0].drainMs,p[1].drainMs,p[2].drainMs,now)
                :masterPulse(channel,uint16_t(cleaning.duration()),8,now);
            if(!issued){cleanFault("pulse_rejected");return;}
            cleanPulseAt=now;cleanIssued=true;
        }else if(!outputs.gate.channel){
            if(!outputs.gate.armed||!elapsed(now,cleanPulseAt,cleaning.duration())){cleanFault("pulse_interrupted");return;}
            outputs.stop();
            if(!cleaning.pulseDone(now)){cleanFault("transition");return;}
            cleanMoveLog();
        }else if(flushing){
            const auto& gate=outputs.gate;
            if(!gate.armed||!gate.openDrains||gate.started!=cleanPulseAt||gate.duration!=cleaning.duration()){
                cleanFault("flush_interrupted");return;
            }
            if(gate.channel!=RINSE_RELAY&&cleaning.step==CleanStep::Fill){
                // The gate keeps each valve open through its own calibrated tail.
                // Keep the same issued pulse and clock until the last valve closes.
                cleaning.move(CleanStep::Drain,now);cleanStatus();
            }
        }else if(outputs.gate.channel!=channel){cleanFault("channel_mismatch");}
        return;
    }
    if(!cleanIdleRemote()){cleanFault("idle_interlock");return;}
    if(cleaning.settleDone(now))cleanMoveLog();
}
bool cleanCli(const char* cmd){
    uint32_t v[7]={};
    // Inspection needs both workflows' current state, including after CLEAN FAULT.
    // This read-only query must not be swallowed by the cleaning ownership gate.
    if(!strcmp(cmd,"batch status")){batchStatus();return true;}
    if(!strcmp(cmd,"clean status")){cleanStatus();return true;}
    if(!strcmp(cmd,"clean reset")){
        if(assayRunning()||cleaning.active()||!cleanIdleRemote()){benchConsole.println("REJECT clean reset");return true;}
        cleaning.reset();for(auto& p:cleanProfiles)p=CleanProfile{};cleanIssued=false;
        gwAccepted=true;benchConsole.println("CLEAN RESET; dirty mask unchanged");cleanStatus();return true;
    }
    if(parseNumbers(cmd,"clean profile",v,7)){
        if(assayRunning()||cleaning.step!=CleanStep::Idle||!cleanIdleRemote()||v[0]<1||v[0]>3){benchConsole.println("REJECT clean profile");return true;}
        CleanProfile p;p.sourceMs=v[1];p.fillMs=v[2];p.settleMs=v[3];p.drainMs=v[4];p.totalMs=v[5];p.cycles=v[6];
        cleanProfiles[v[0]-1]=p.valid()?p:CleanProfile{};gwAccepted=p.valid();benchConsole.println(gwAccepted?"CLEAN PROFILE staged":"REJECT profile bounds");return true;
    }
    if(parseNumbers(cmd,"clean start",v,1)){
        if(!(WQ_ENABLE_CLEAN_SUPERVISED||WQ_FLOW_SIMULATED)||!WQ_CONTROL_AVAILABLE||!WQ_COMMAND_LINK||assayRunning()
            ||cleaning.step!=CleanStep::Idle||!cleanIdleRemote()||!flowReady()||v[0]!=ALL_VIALS||!dirtyStore.healthy()){
            benchConsole.println("REJECT clean start");return true;
        }
        const uint8_t m=uint8_t(v[0]);
        if(!CleanPlan::compatible(m,cleanProfiles)){benchConsole.println("REJECT missing or inconsistent shared clean profiles");return true;}
        // Journal before any pulse, even if cleaning previously clean vials.
        if(!dirtyStore.mark(m)||!cleaning.start(m,cleanProfiles,millis())){benchConsole.println("REJECT dirty journal or plan");return true;}
        gwAccepted=true;cleanMoveLog();return true;
    }
    if(parseNumbers(cmd,"clean route",v,1)){
        if(v[0]<1||v[0]>3||!cleanIdleRemote()||!cleaning.route(uint8_t(v[0]),millis()))benchConsole.println("REJECT clean route");
        else{gwAccepted=true;cleanMoveLog();}
        return true;
    }
    if(parseNumbers(cmd,"clean verify",v,1)){
        if(v[0]<1||v[0]>3||!cleanIdleRemote()||!cleaning.verify(uint8_t(v[0]),millis())){benchConsole.println("REJECT clean verification");return true;}
        if(cleaning.step==CleanStep::Complete){
            if(cleaning.verified!=cleaning.mask||!dirtyStore.verified(cleaning.mask)){cleanFault("journal_commit");return true;}
            benchConsole.println("CLEAN COMPLETE operator-verified rinse, not chemical residue measurement");
        }
        gwAccepted=true;cleanMoveLog();return true;
    }
    if((cleaning.active()||cleaning.step==CleanStep::Fault)&&(!strcmp(cmd,"stop")||!strcmp(cmd,"clean stop"))){if(cleaning.active())cleanFault("operator_stop");else stopAll();return true;}
    if(cleaning.active()||cleaning.step==CleanStep::Fault){benchConsole.println("REJECT cleaning owns controls or fault; use clean status/reset");return true;}
    return false;
}

bool gatewayCli(const char* line){
    if(WQ_FLOW_SIMULATED&&!strncmp(line,"gw ",3)){benchConsole.println("FLOW SIM REJECT gateway; local console only");return true;}
    if(!strncmp(line,"gw hello ",9)){
        if(!gwHex(line+9,32))return true;
        benchConsole.printf("GW HELLO {\"version\":1,\"nonce\":\"%s\",\"boot_id\":\"%s\",\"last_seq\":%lu,\"uptime_ms\":%lu}\n",
            line+9,gwBoot,(unsigned long)gwSequence.last,(unsigned long)millis());
        return true;
    }
    if(strncmp(line,"gw ",3))return false;
    GatewayRequest r;
    if(!r.parse(line)){benchConsole.println("GW ERROR malformed");return true;}
    gwAccepted=false;const char* reason="rejected";
    if(strcmp(r.boot,gwBoot))reason="boot_mismatch";
    else if(!gwSequence.consume(r.seq))reason="sequence_mismatch";
    else if(!gwAllowed(r.cmd))reason="unsupported";
    else{
        // Use the same interlocks as the console, with explicit handler results.
        if(cleaning.active()||cleaning.step==CleanStep::Fault)cleanCli(r.cmd);
        else if(batch.held()){if(!cleanCli(r.cmd))batchCli(r.cmd);}
        else if(!cleanCli(r.cmd)&&!batchCli(r.cmd)){
            if(!no2Cli(r.cmd)&&!no3Cli(r.cmd))nh3Cli(r.cmd);
        }
        if(gwAccepted)reason="accepted";
    }
    benchConsole.printf("GW ACK {\"version\":1,\"boot_id\":\"%s\",\"request_id\":\"%s\",\"seq\":%lu,\"accepted\":%s,\"reason\":\"%s\",\"uptime_ms\":%lu,\"batch_id\":\"%s\"}\n",
        gwBoot,r.id,(unsigned long)r.seq,gwAccepted?"true":"false",reason,(unsigned long)millis(),batchId);
    return true;
}

void printStatus(){
    benchConsole.printf("link=%d local=%u armed=%d slave_state=%u slave_ch=%u temp_c=",linked,outputs.gate.channel,outputs.gate.armed,remoteState,remoteChannel);
    if(linked&&uint16_t(remoteTemp)!=INVALID_TEMP)benchConsole.printf("%.2f",remoteTemp/100.0f);else benchConsole.print("INVALID");
    benchConsole.printf(WQ_FLOW_PHYSICAL?" slave_gpio1_v=%.4f slave_gpio2_v=%.4f":" ads1_pin_v=%.4f ads2_pin_v=%.4f",adc1,adc2);
    float ph=(adc1*WQ_ADC1_SCALE)*WQ_PH_SLOPE+WQ_PH_OFFSET;
    if(WQ_ADC1_SCALE>0&&WQ_PH_SLOPE!=0&&isfinite(ph)&&ph>=0&&ph<=14)benchConsole.printf(" ph=%.3f",ph);else benchConsole.print(" ph=UNCALIBRATED_OR_INVALID");
    if(WQ_ADC2_SCALE>0&&WQ_TDS_FACTOR>0&&linked&&uint16_t(remoteTemp)!=INVALID_TEMP){
        float t=remoteTemp/100.0f;float raw=adc2*WQ_ADC2_SCALE;float v=raw/(1+0.02f*(t-25));
        float ppm=(133.42f*v*v*v-255.86f*v*v+857.39f*v)*0.5f*WQ_TDS_FACTOR;
        if(isfinite(ppm)&&raw>=0&&raw<2.3f&&t>=0&&t<=50&&ppm>=0&&ppm<=1000)benchConsole.printf(" tds_ppm=%.1f",ppm);else benchConsole.print(" tds=OUT_OF_RANGE");
    }else benchConsole.print(" tds=UNCALIBRATED_OR_INVALID");
#if defined(WQ_USB_BENCH)
    benchConsole.printf(" flow_sync=%u",unsigned(flowReady()));
#endif
    benchConsole.printf(" cal_mask=0x%02x all_calibrated=%u dirty_mask=%u storage_ok=%u relay_mask=%u clean_step=%s\n",
        unsigned(calMask),unsigned(calMask==0x7f),unsigned(dirtyStore.mask()),unsigned(dirtyStore.healthy()),
        unsigned(outputs.gate.outputMask()),cleanStepName(cleaning.step));
}

void operatorStop(){
    // Latch the active workflow as faulted so a local STOP cannot resume it.
    if(cleaning.active())cleanFault("operator_stop");
    else if(batch.running())batchFault("operator_stop");
    else if(no2.active())no2Fault("operator_stop");
    else if(no3.active())no3Fault("operator_stop");
    else if(nh3.active())nh3Fault("operator_stop");
    else stopAll();
}

#if defined(WQ_PRODUCTION_CANDIDATE) && WQ_FLOW_PHYSICAL && WQ_WIFI_TRANSPORT
// UART maintenance is separate from the authenticated network command parser.
// STOP is processed before workflow dispatch; other service commands retain their interlocks.
#if defined(WQ_USB_BENCH)
static bool usbObserved=false;
static uint32_t usbSeenAt=0;
static void usbSupervisionTick(uint32_t now){
    if(!usbObserved || !elapsed(now,usbSeenAt,5000))return;
    usbObserved=false;
    if(batch.running()||cleaning.active()){
        operatorStop();
        Serial.println("USB FAULT supervision_lost");
    }
}
#endif
bool masterServiceCli(const char* service){
    if(!service)return false;
    uint32_t v[2]={};
#if defined(WQ_USB_BENCH)
    // This build has no network console. Keep the same boot/sequence checks,
    // accepted command set, operator prompts and hardware interlocks.
    if(!strcmp(service,"usb status")){
        usbSeenAt=millis();usbObserved=true;
        printStatus();batchStatus();cleanStatus();
        const auto cal=(no2Profile.valid()?1:0)|(no3Profile.valid()?2:0)|(nh3Profile.valid()?4:0);
        const bool imaging=batch.running()&&batch.work==BatchWork::Image;
        const unsigned staged=(no2Profile.drops[0]?1u:0u)|(no3Profile.drops[0]?2u:0u)|(nh3Profile.drops[0]?4u:0u);
        Serial.printf("USB DROPS %u %u\n",unsigned(dropMask),staged);
        Serial.printf("USB MASTER %s %lu %u %u %u %u %lu\n",gwBoot,(unsigned long)gwSequence.last,
            unsigned(flowReady()),unsigned(cal),unsigned(CleanPlan::compatible(ALL_VIALS,cleanProfiles)),
            unsigned(imaging&&batchOptical),(unsigned long)(imaging&&batchImageIssued(batch.owner)?batchCaptureId(batch.owner):0));
        return false;
    }
    if(!strncmp(service,"gw ",3)){
        if(!usbObserved||elapsed(millis(),usbSeenAt,5000))Serial.println("GW ERROR status_required");
        else gatewayCli(service);
        return false;
    }
#endif
    if(!strcmp(service,"status")){
        benchConsole.serviceReply=true;printStatus();benchConsole.serviceReply=false;
    }else if(!strcmp(service,"stop")||!strcmp(service,"flow estop")){
        // Keep workflow fault events on the authenticated console for Kiosk.
        operatorStop();Serial.println("SERVICE STOP requested");return true;
    }else if(cleaning.active()||cleaning.step==CleanStep::Fault||batch.held()){
        Serial.println("SERVICE REJECT workflow owns controls; stop or status only");
    }else if(parseNumbers(service,"outpulse",v,2)){
        // Local physical output test; never arm or pulse the remote dosing pumps.
        bool ok=WQ_ENABLE_CAL_PULSE&&relayAssigned(v[0])
            &&v[1]>=CAL_MIN_MS&&v[1]<=MAX_PULSE_MS
            &&flowReady()&&!outputs.gate.armed&&!outputs.gate.channel&&!remoteState&&!remoteChannel
            &&!assayBlocked(AssayId::None,no2,no3,nh3)&&dirtyStore.mark(ALL_VIALS);
        if(ok){
            ok=poll()&&flowReady()&&!remoteState&&!remoteChannel;
            if(ok)ok=masterArm(millis())&&masterPulse(uint8_t(v[0]),uint16_t(v[1]),8,millis());
            if(!ok)stopAll();
        }
        if(ok)Serial.printf("SERVICE OUT%u PULSE ACCEPTED not measured\n",unsigned(v[0]));
        else Serial.println("SERVICE REJECT local output interlock");
    }else if(parseNumbers(service,"prime",v,2)){
        bool ok=WQ_ENABLE_CAL_PULSE&&v[0]>=1&&v[0]<=7&&v[1]>=CAL_MIN_MS&&v[1]<=MAX_PRIME_MS
            &&flowReady()&&!outputs.gate.armed&&!outputs.gate.channel&&!remoteState&&!remoteChannel
            &&!assayBlocked(AssayId::None,no2,no3,nh3)&&dirtyStore.mark(ALL_VIALS);
        if(ok){
            ok=poll()&&flowReady()&&!remoteState&&!remoteChannel;
            if(ok)ok=command(0,0)&&flowReady()&&!remoteState&&!remoteChannel;
            if(ok)ok=command(CMD_ARM,0)&&poll()&&flowReady()&&remoteState==1&&!remoteChannel;
            if(ok)ok=command(uint16_t(PRIME_COMMAND_BASE+v[0]),uint16_t(v[1]));
            if(ok){remoteState=2;remoteChannel=uint16_t(v[0]);}else stopAll();
        }
        Serial.println(ok?"SERVICE PRIME ACCEPTED not measured":"SERVICE REJECT prime interlock");
    }else if(parseNumbers(service,"calpulse",v,2)){
        bool ok=WQ_ENABLE_CAL_PULSE&&v[0]>=1&&v[0]<=7&&v[1]>=CAL_MIN_MS&&v[1]<=MAX_PULSE_MS
            &&linked&&flowReady()&&!outputs.gate.armed&&!outputs.gate.channel&&!remoteState&&!remoteChannel
            &&!assayBlocked(AssayId::None,no2,no3,nh3)&&dirtyStore.mark(ALL_VIALS);
        if(ok){
            // Refresh the peer lease after the persistent dirty journal write.
            ok=poll()&&flowReady()&&!remoteState&&!remoteChannel;
            if(ok)ok=command(0,0)&&flowReady()&&!remoteState&&!remoteChannel;
            if(ok)ok=masterArm(millis())&&command(CMD_ARM,0);
            if(ok)ok=poll()&&flowReady()&&remoteState==1&&!remoteChannel;
            if(ok)ok=command(uint16_t(v[0]),uint16_t(v[1]));
            if(ok){remoteState=2;remoteChannel=uint16_t(v[0]);}
            else stopAll();
        }
        if(ok)Serial.println("SERVICE PULSE ACCEPTED not measured");
        else Serial.printf("SERVICE REJECT enabled=%u link=%u sync=%u fresh=%u armed=%u local=%u remote_state=%u remote_ch=%u assay_blocked=%u storage=%u\n",
            unsigned(WQ_ENABLE_CAL_PULSE),unsigned(linked),unsigned(flowSynced),unsigned(flowReady()),
            unsigned(outputs.gate.armed),unsigned(outputs.gate.channel),unsigned(remoteState),unsigned(remoteChannel),
            unsigned(assayBlocked(AssayId::None,no2,no3,nh3)),unsigned(dirtyStore.healthy()));
    }else Serial.println("SERVICE REJECT unsupported");
    return false;
}
#endif

#if defined(WQ_LIGHT_OFF_LEVEL) && !WQ_ENABLE_OUTPUTS
static_assert(WQ_LIGHT_OFF_LEVEL==LOW || WQ_LIGHT_OFF_LEVEL==HIGH,"Verify OUT8 inactive level");
#if !defined(WQ_WIFI_TRANSPORT) || !WQ_WIFI_TRANSPORT
#error "Light-only diagnostic requires Wi-Fi commissioning firmware"
#endif
static bool lightOn=false;
static uint32_t lightSince=0;
static void lightOff(){digitalWrite(EITEK_RELAYS[7],WQ_LIGHT_OFF_LEVEL);lightOn=false;}
static void lightBegin(){lightOff();pinMode(EITEK_RELAYS[7],OUTPUT);}
static void lightTick(){
    if(lightOn && (uint32_t(millis()-lightSince)>=60000u || outputs.gate.armed || remoteChannel || assayRunning() || cleaning.active() || batch.held()))lightOff();
    static char line[32];static unsigned n=0;static bool overflow=false;
    for(unsigned budget=0;budget<32 && Serial.available();++budget){
        int c=Serial.read();
        if(c=='\r'||c=='\n'){
            if(!overflow && n){
                line[n]=0;
                if(!strcmp(line,"light off"))lightOff();
                else if(!strcmp(line,"light on") && !lightOn && !outputs.gate.armed && !remoteChannel && !assayRunning() && !cleaning.active() && !batch.held()){
                    lightSince=millis();digitalWrite(EITEK_RELAYS[7],!WQ_LIGHT_OFF_LEVEL);lightOn=true;
                }
                Serial.printf("LIGHT OUT8 on=%u\n",unsigned(lightOn));
            }
            n=0;overflow=false;
        }else if(n<sizeof(line)-1)line[n++]=char(c);else overflow=true;
    }
}
#endif

void setup(){
#if defined(WQ_LIGHT_OFF_LEVEL) && !WQ_ENABLE_OUTPUTS
    lightBegin();
#endif
    outputs.begin();benchConsole.begin(115200);snprintf(gwBoot,sizeof(gwBoot),"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());dirtyStore.begin();if(!WQ_FLOW_PHYSICAL){Wire.begin(9,8);Wire.setTimeOut(25);
    adcReady=ads.begin(WQ_ADS_ADDRESS,&Wire);if(adcReady)ads.setGain(GAIN_TWOTHIRDS);}
    bus.begin(18,17);
#if WQ_ESPNOW_DRYRUN || WQ_ESPNOW_FLOW
    benchWatchdogBegin();
#endif
    benchConsole.println("EITEK bench V2: status | inventory | arm | pulse CH MS | calpulse CH MS | volume CH UL | capture | stop");
    inventory(true,false);
    startWifiOnboarding(true); startBenchConsole();
    benchConsole.println("CLEAN Y6 10 mL/vial: clean status | clean profile ID 0 FILL_MS 60000 DRAIN_MS TOTAL_MS 2 | clean start 7");
    cleanStatus();
    benchConsole.println("BATCH supervised: batch start manual MASK | batch start scheduled | batch status");
    benchConsole.println("NH3 supervised only: nh3 profile 0 SAMPLE_MS R1_UL R2_UL DRAIN_MS TOTAL_MS | start | confirm | image ID | reset | status");
    benchConsole.println("NO3 supervised only: no3 profile 0 SAMPLE_MS R1_UL R2_UL R3_UL DRAIN_MS TOTAL_MS | start | confirm | image ID | reset | status");
    benchConsole.println("NO2 supervised only: no2 profile 0 SAMPLE_MS R1_UL R2_UL DRAIN_MS TOTAL_MS (see docs), no2 start | confirm | image ID | reset | status");
}
void loop(){
#if defined(WQ_LIGHT_OFF_LEVEL) && !WQ_ENABLE_OUTPUTS
    lightTick();
#endif
    #if WQ_ESPNOW_DRYRUN || WQ_ESPNOW_FLOW
    benchWatchdogTick(&outputs);
    #endif
    uint32_t now=millis();outputs.tick(now);
#if defined(WQ_PRODUCTION_CANDIDATE) && WQ_FLOW_PHYSICAL
    static uint32_t gatewayGeneration=benchConsole.sessionGeneration();
    const uint32_t nextGeneration=benchConsole.sessionGeneration();
    if(nextGeneration!=gatewayGeneration){gatewayGeneration=nextGeneration;outputs.stop();linked=false;flowSynced=false;bus.invalidateSession();}
#endif
#if defined(WQ_PRODUCTION_CANDIDATE) && WQ_FLOW_PHYSICAL && WQ_WIFI_TRANSPORT
#if defined(WQ_USB_BENCH)
    usbSupervisionTick(now);
#endif
    if(masterServiceCli(benchConsole.serviceLine()))return;
    const uint8_t activeRelay=outputs.gate.channel;
    // A shared fill has no single destination vial, even when one assay owns the step.
    const bool sharedFill=activeRelay==SAMPLE_RELAY||activeRelay==RINSE_RELAY||outputs.gate.openDrains;
    benchConsole.observeTwin(now,activeRelay,linked&&!elapsed(now,lastGood,LINK_LEASE_MS),
        sharedFill?0:cleaning.active()?cleaning.owner:batch.running()?batch.owner:0,outputs.gate.outputMask());
#endif
#if WQ_ESPNOW_DRYRUN
    if(dryPaused&&elapsed(now,dryPauseAt,3000)){dryPaused=false;benchConsole.println("DRY RESUME heartbeat");}
    if(!dryPaused)
#endif
    if(elapsed(now,lastPoll,250)){lastPoll=now;bool ok=poll();if(!ok&&WQ_LINK_ENABLED){outputs.stop();
#if WQ_ESPNOW_DRYRUN
        drySynced=false;dryHasLast=false;
#endif
    }}
    if(!cleaning.active()&&!batch.running()&&!no2.active()&&!no3.active()&&!nh3.active()&&!outputs.gate.channel&&remoteChannel==0&&elapsed(now,lastSample,1000)){lastSample=now;
        // Check bus presence before library conversion to avoid missing-device busy wait.
        if(adcReady){Wire.beginTransmission(WQ_ADS_ADDRESS);if(Wire.endTransmission()==0){
            // Nonblocking conversion polling with bounded timeout.
            auto sample=[](uint16_t mux)->float{
                ads.startADCReading(mux,false);uint32_t start=millis();
                while(!ads.conversionComplete()){outputs.tick(millis());if(elapsed(millis(),start,40))return NAN;delay(1);}
                return ads.computeVolts(ads.getLastConversionResults());
            };
            adc1=sample(ADS1X15_REG_CONFIG_MUX_SINGLE_0);adc2=sample(ADS1X15_REG_CONFIG_MUX_SINGLE_1);
        }else{adc1=adc2=NAN;}}
        printStatus();
    }
    if(cleaning.active()||cleaning.step==CleanStep::Fault){
        const char* cmd=cli.read();if(cmd&&!gatewayCli(cmd))cleanCli(cmd);
        cleanTick();return;
    }
    if(batch.held()){
        const char* cmd=cli.read();if(cmd&&!gatewayCli(cmd)&&!cleanCli(cmd))batchCli(cmd);
        batchTick();return;
    }
    no2Tick();no3Tick();nh3Tick();
    const char* s=cli.read();if(!s)return;
#if WQ_ESPNOW_FLOW
    if(!strcmp(s,"flow status")){benchConsole.printf("FLOW mode=%s link=%u sync=%u local=%u remote=%u\n",WQ_FLOW_PHYSICAL?"physical":"simulation",unsigned(linked),unsigned(flowSynced),unsigned(outputs.gate.channel),unsigned(remoteChannel));return;}
#endif
    #if WQ_ESPNOW_DRYRUN
    if(dryCli(s))return;
    #endif
    if(gatewayCli(s)||cleanCli(s)||batchCli(s))return;
    unsigned ch=0,ms=0;uint32_t args[2]={};
    if(!strcmp(s,"stop")){operatorStop();benchConsole.println("STOP");}
    else if(no2Cli(s)||no3Cli(s)||nh3Cli(s))return;
    else if(assayBlocked(AssayId::None,no2,no3,nh3)){benchConsole.println("REJECT assay owns controls; use no2/no3/nh3 status/reset");return;}
    else if(!strcmp(s,"adc scan")){
        if(WQ_ENABLE_OUTPUTS||outputs.gate.armed||outputs.gate.channel||remoteChannel||assayRunning()){
            benchConsole.println("ADC REJECT unsafe scan");return;
        }
        for(uint8_t address=0x48;address<=0x4b;++address){
            Wire.beginTransmission(address);
            uint8_t rc=Wire.endTransmission();
            benchConsole.printf("ADC PROBE address=0x%02x result=%u\n",unsigned(address),unsigned(rc));
        }
        adcReady=ads.begin(WQ_ADS_ADDRESS,&Wire);
        if(adcReady)ads.setGain(GAIN_TWOTHIRDS);
        else {adc1=NAN;adc2=NAN;}
        benchConsole.printf("ADC configured=0x%02x ready=%u\n",unsigned(WQ_ADS_ADDRESS),unsigned(adcReady));
    }
    else if(!strcmp(s,"status"))printStatus();
    else if(!strcmp(s,"inventory")){
        if(!outputs.gate.armed&&!remoteChannel&&remoteState!=STATE_CAMERA_BUSY)inventory(true,false);else benchConsole.println("REJECT busy");
    }else if(!strcmp(s,"capture")){
        if(!canMasterCapture(linked,outputs.gate.armed,remoteState,remoteChannel)){benchConsole.println("REJECT: disarm both controllers before capture");return;}
        if(command(CMD_CAPTURE,0)){remoteState=STATE_CAMERA_BUSY;benchConsole.printf("CAM REQUEST %u (JPEG on slave UART)\n",seq?unsigned(seq):65536u);}
        else benchConsole.println("REJECT: capture not acknowledged");
    }else if(!strcmp(s,"arm")){if(!WQ_COMMAND_LINK||!canMasterArm(linked,outputs.gate.channel!=0,remoteState,remoteChannel)){benchConsole.println("REJECT: link or remote busy/fault");return;}
        if(!dirtyStore.mark(ALL_VIALS)){benchConsole.println("REJECT dirty journal");return;}
        if(!masterArm(millis())){benchConsole.println("REJECT: outputs disabled");return;}
        if(!command(CMD_ARM,0))outputs.stop();else remoteState=1;benchConsole.println(outputs.gate.armed?"ARM request accepted":"REJECT");}
    else if(parsePulse(s,"pulse",ch,ms)){
        // Y1 is intentionally unconnected. No concurrent local/remote loads during bench tests.
        bool ok=relayAssigned(ch)&&ms<=MAX_PULSE_MS&&linked&&remoteState==1&&remoteChannel==0&&masterPulse(ch,ms,8,millis());
        benchConsole.println(ok?"OK":"REJECT");
    }else if(parseNumbers(s,"calpulse",args,2)||parseNumbers(s,"volume",args,2)){
        outputs.tick(millis());const bool raw=!strncmp(s,"calpulse ",9);
        const uint32_t pump=args[0],amount=args[1];
        bool ok=pump>=1&&pump<=7&&amount>0&&linked&&outputs.gate.armed&&!outputs.gate.channel&&remoteState==1&&remoteChannel==0;
        if(ok){
            if(raw)ok=(WQ_ENABLE_CAL_PULSE||WQ_FLOW_SIMULATED)&&amount>=CAL_MIN_MS&&amount<=MAX_PULSE_MS;
            else ok=amount<=CAL_MAX_UL&&(calMask&(1u<<(pump-1)));
        }
        if(ok){ok=command(uint16_t(raw?pump:VOLUME_COMMAND_BASE+pump),uint16_t(amount));
            if(ok){remoteState=2;remoteChannel=uint16_t(pump);}else stopAll();}
        benchConsole.println(ok?"ACCEPTED not measured":"REJECT");
    }else benchConsole.println("Unknown command");
}
