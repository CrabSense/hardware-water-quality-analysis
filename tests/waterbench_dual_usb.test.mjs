// Exercise a temporary copy in an isolated browser with no access to any serial port.
import {test} from 'node:test';
import assert from 'node:assert/strict';
import {existsSync,readFileSync,mkdtempSync,writeFileSync,rmSync} from 'node:fs';
import {join} from 'node:path';
import {tmpdir} from 'node:os';
import {pathToFileURL} from 'node:url';
import {spawnSync} from 'node:child_process';

const chrome=[process.env.CHROME_BIN, 'C:/Program Files/Google/Chrome/Application/chrome.exe',
 '/usr/bin/chromium','/usr/bin/google-chrome'].find(p=>p&&existsSync(p));
const html=readFileSync(new URL('../tools/waterbench-calibration.html',import.meta.url),'utf8');
const fake=String.raw`
const sent=[],profiles=Array(7).fill(null),ports={};
let fault='',pendingFit,mask=0;
function answer(cmd,master){
 if(master){
  if(cmd==='status')return 'link=1 local=0 armed=0 slave_state=0 slave_ch=0 slave_gpio1_v=1 slave_gpio2_v=1 cal_mask=0x'+mask.toString(16).padStart(2,'0')+' dirty_mask=0 storage_ok=1 relay_mask=0 clean_step=idle';
  if(cmd==='stop')return 'SERVICE STOP requested';
  if(/^calpulse [1-7] 250$/.test(cmd))return 'SERVICE PULSE ACCEPTED not measured';
  throw Error(cmd);
 }
 if(cmd==='status')return 'CAM UART state=0 estop=0\nPUMP_IO active_low=1 high_mask=0x'+(fault==='pin'?'fe':'ff')+'\narmed=0 ch=0';
 if(cmd==='cal list')return 'CAL mask=0x'+mask.toString(16).padStart(2,'0')+' storage=ready\n'+profiles.map((v,i)=>{
  const values=v||[0,0,0,0,0,0];
  return 'CAL CH'+(fault==='order'?1:i+1)+' '+(v?'verified':'unverified')+' '+['lo_ms','lo_ul','hi_ms','hi_ul','check_ms','check_ul'].map((k,n)=>k+'='+values[n]).join(' ')+' draft=0';
 }).join('\n');
 const args=cmd.split(' ').slice(2).map(Number);
 if(cmd.startsWith('cal fit ')){
  pendingFit=args;
  if(fault==='stop'){queueMicrotask(stopHardware);return ''}
  return 'CAL FITTED verify_required';
 }
 if(cmd.startsWith('cal verify ')){
  const [ch,lo,x,,,hi,y]=pendingFit;
  if(ch!==args[0])throw Error('channel');
  profiles[ch-1]=[lo,x,hi,y,args[1],args[2]+(fault==='mismatch'?1:0)];
  mask|=1<<(ch-1);
  return 'CAL VERIFIED';
 }
 throw Error(cmd);
}
function mock(pid){
 let controller;
 return {getInfo:()=>({usbProductId:pid,usbVendorId:0x1a86}),open:async function(){
  this.readable=new ReadableStream({start(c){controller=c}});
  this.writable=new WritableStream({write(data){
   const cmd=new TextDecoder().decode(data).trim();
   sent.push(cmd);
   const result=answer(cmd,pid===0x7523);
   const raw=new TextEncoder().encode('noise\r\n'+result+'\r\n');
   controller.enqueue(raw.slice(0,17));controller.enqueue(raw.slice(17));
  }});
  ports[pid]=this;
 },close:async()=>{}};
}
Object.defineProperty(navigator,'serial',{value:{getPorts:async()=>[],requestPort:async({filters})=>mock(fault==='role'?0x7523:filters[0].usbProductId)}});
`;
const scenario=String.raw`
(async()=>{
 const check=(v,k)=>{if(!v)throw Error(k+' | '+calNote+' | '+notice+' | '+sent.slice(-4).join(','))};
 const tick=()=>new Promise(r=>setTimeout(r,10));
 const click=id=>{check($(id)&&!$(id).disabled,'disabled '+id);$(id).click()};
 function fill(x){
  const form=$('entry');
  Object.entries({lo:500,hi:1500,lo1:x,lo2:x,lo3:x,hi1:3*x,hi2:3*x,hi3:3*x,check:1000,measured:2*x}).forEach(([k,v])=>form.elements[k].value=String(v));
  form.elements.lo.dispatchEvent(new Event('input',{bubbles:true}));
 }
 check(!session&&!slave&&!sent.length&&view==='dose','auto-open');
 click('usbBtn');click('isolated');click('portSelect');await tick();
 check(session&&view==='dose','master');
 fault='role';click('slaveLink');click('slaveIsolated');click('pickSlave');await tick();
 check(!slave,'role');$('modal').close();
 fault='';click('slaveLink');click('slaveIsolated');click('pickSlave');await tick();
 check(slave&&session&&!sent.length,'dual');
 const observe=(key,value)=>{
  const el=document.querySelector('[data-observe="'+key+'"]');
  el.value=value;el.dispatchEvent(new Event('change',{bubbles:true}));
 };
 const noOutput=()=>{observe('input','on');observe('output','off');observe('motor','still')};
 noOutput();
 check($('observationNote').textContent.includes('IN sáng, OUT tắt, bơm đứng yên'),'manual report');
 document.querySelector('[data-ch="2"]').click();
 check(!$('observationNote').textContent,'independent channel');
 noOutput();check($('observationNote').textContent.includes('CH1, CH2'),'multiple channels');
 observe('after','moving');check($('observationNote').querySelector('.error'),'runaway warning');
 document.querySelector('[data-act="clearObservations"]').click();
 check(!$('observationNote').textContent,'clear this channel');
 document.querySelector('[data-ch="1"]').click();
 check(document.querySelector('[data-observe="input"]').value==='on'&&!sent.length&&!logs.length,'local notes only');
 report(slaveLostNotice,'notice');
 for(const f of ['order','pin']){
  fault=f;await readCal();check(!calTable&&$('pulseBtn').disabled,'failure '+f);
  check(notice===slaveLostNotice,'failed read preserves warning');
 }
 fault='';await readCal();await readStatus();check(calTable?.mask===0,'table');
 check(!notice.includes('Mất COM8'),'resolved disconnect');
 document.querySelector('[data-page="control"]').click();
 check($('observations').dataset.channel==='1'&&$('observationNote').textContent.includes('IN sáng'),'control page notes');
 document.querySelector('[data-output="4"]').click();
 $('msInput').value='10000';$('msInput').dispatchEvent(new Event('input',{bubbles:true}));
 click('pulseBtn');click('verified');check($('fire').disabled,'no polarity');
 check($('modal').textContent.includes('10 giây')&&$('modal').textContent.includes('calpulse 4 10000')&&$('polarityInfo').textContent.includes('Kích LOW · Nghỉ HIGH'),'pulse details');
 $('offLevel').value='LOW';$('offLevel').onchange();check($('fire').disabled,'wrong polarity');
 $('offLevel').value='';$('offLevel').onchange();check($('fire').disabled&&$('levelHint').textContent.includes('Chưa đo'),'reset hint');
 $('modal').close();
 document.querySelector('[data-ms="250"]').click();
 document.querySelector('[data-page="dose"]').click();
 fill(1);$('entry').elements.lo1.value='2';paintDual();check($('writeCal').disabled,'bad repeat');
 for(let n=1;n<=7;n++){
  document.querySelector('[data-ch="'+n+'"]').click();fill(n);
  click('writeCal');click('calConfirmed');click('commitCal');await tick();
  check(calTable?.mask===(1<<n)-1&&logs.length===n,'save '+n);
 }
 check(!sent.some(x=>x.includes('pulse')),'auto-pulse');
 fill(2);click('writeCal');click('calConfirmed');check($('commitCal').disabled,'overwrite');
 fault='mismatch';click('replaceCal');click('commitCal');await tick();check(!calTable&&logs.length===7,'readback');
 fault='';await readCal();fill(3);click('writeCal');click('calConfirmed');click('replaceCal');
 fault='stop';click('commitCal');await tick();
 check(sent.at(-1)==='stop'&&!calTable&&logs.length===7,'stop');
 fault='';await readCal();await readStatus();noOutput();click('pulseBtn');click('verified');
 $('offLevel').value='HIGH';$('offLevel').onchange();click('fire');await tick();
 check(sent.slice(-3).join(',')==='status,status,calpulse 7 250','one pulse after two checks');
 check(!$('observationNote').textContent&&notice.includes('Chưa xác nhận OUT')&&logs.length===7,'ack is not a measurement');
 document.body.textContent='DUAL_TEST_OK';
})().catch(e=>document.body.textContent='DUAL_FAILED '+e.stack);
`;
function runPage(html,fake,scenario,hash){
 const dir=mkdtempSync(join(tmpdir(),'wb-dual-'));
 try{
  const file=join(dir,'dual.html');
  writeFileSync(file,html.replace('<script>',()=>'<script>'+fake+'</script><script>').replace('</body>',()=>'<script>'+scenario+'</script></body>'));
  const result=spawnSync(chrome,['--headless','--no-first-run','--disable-background-networking','--disable-gpu','--disable-extensions','--user-data-dir='+join(dir,'profile'),'--virtual-time-budget=6000','--dump-dom',pathToFileURL(file).href+hash],{encoding:'utf8',timeout:30000,windowsHide:true,maxBuffer:2048000});
  assert.equal(result.status,0,result.error?.message||result.stderr.slice(-300));
  const body=result.stdout.split('<body>')[1]?.split('</body>')[0]||'';
  assert.equal(body.slice(0,600),'DUAL_TEST_OK');
 }finally{rmSync(dir,{recursive:true,force:true,maxRetries:4,retryDelay:250})}
}
test('WaterBench reads, verifies and records seven channels on independent USB ports',{skip:!chrome},()=>{
 runPage(html,fake,scenario,'#dose');
});
test('COM8 camera requires fresh support, idle outputs and a complete JPEG',{skip:!chrome},()=>{
 const cameraPage=readFileSync(new URL('../tools/waterbench-test.html',import.meta.url),'utf8');
 runPage(cameraPage,"Object.defineProperty(navigator,'serial',{value:{}});",String.raw`
(async()=>{
 const check=(v,k)=>{if(!v)throw Error(k)};
 check(selected.group==='cam'&&!portSession,'camera tab, no auto-open');
 const s=portSession=sessionFor({});
 let mode='old',bad=false;
 const writes=[];
 s.writer={write:async data=>{
  const cmd=new TextDecoder().decode(data).trim();
  writes.push(cmd);
  const line=x=>processLine(s,x);
  if(cmd==='status'){
   if(mode!=='old')line('CAM UART state='+(mode==='busy'?3:0)+' estop='+(mode==='stop'?1:0));
   line('PUMP_IO active_low=1 high_mask=0xff');
   line('armed='+(mode==='armed'?1:0)+' ch=0');
   return;
  }
  check(/^capture [1-9]\d*$/.test(cmd),'no pump commands');
  const id=cmd.split(' ')[1];
  const canvas=document.createElement('canvas');canvas.width=160;canvas.height=120;
  const bytes=Uint8Array.from(atob(canvas.toDataURL('image/jpeg').split(',')[1]),c=>c.charCodeAt(0));
  line('CAM WAIT '+id);
  line('CAM BEGIN '+id+' 12 160 120 '+bytes.length+' '+(bad?'00000000':crc32(bytes).toString(16).padStart(8,'0')));
  for(let i=0;i<bytes.length;i+=32)line('CAM DATA '+id+' '+i+' '+Array.from(bytes.slice(i,i+32),b=>b.toString(16).padStart(2,'0')).join(''));
  line('CAM END '+id);
 }};
 for(mode of ['old','busy','stop','armed']){
  await readStatus(s);check($('fire').disabled,'lock '+mode);
 }
 mode='idle';await readStatus(s);check(!$('fire').disabled,'camera ready');
 mode='old';await capture(s);
 check(writes.every(cmd=>cmd==='status')&&$('photo').hidden,'no stale support');
 mode='idle';await readStatus(s);await capture(s);
 check(!$('photo').hidden&&s.image&&$('download').download.endsWith('.jpg'),'JPEG preview');
 bad=true;await capture(s);
 check(!s.image&&$('photo').hidden&&writes.filter(c=>c.startsWith('capture ')).length===2,'CRC failure');
 document.body.textContent='DUAL_TEST_OK';
})().catch(e=>document.body.textContent='DUAL_FAILED '+e.stack);
`,'#camera');
});

// Correlated USB responses from virtual boards only. Never prompt for a real port.
const batchPage=readFileSync(new URL('../tools/waterbench-test.html',import.meta.url),'utf8');
const batchPorts=String.raw`
const wire=[],commands=[],board={
 now: Date.parse('2026-12-23T10:59:59+07:00'),boot:'5717deb9934cf114',seq:0,sync:0,cal:0,dirty:7,profiles:0,wash:0,step:'idle',
 batch:{batch_id:'',state:0,mask:0,work:0,owner:0,route_pending:0,no2:'idle',no3:'idle',nh3:'idle'}
};
Date.now=()=>board.now;
function respond(master,line){
 wire.push(line);
 const x=board;
 if(!master){
  if(line!=='usb status')throw Error('Unexpected slave command');
  return 'CAM UART state=0 estop=0\nPUMP_IO active_low=1 high_mask=0xff\narmed=0 ch=0\nUSB SLAVE '+x.cal;
 }
 if(line==='stop'){x.sync=1;return 'SERVICE STOP requested'}
 if(line==='usb status'){
  const clean={step:x.step,storage_ok:true,dirty_mask:x.dirty,ready_for_assay:!x.dirty,vial:1,cycle:0};
  return 'link=1 local=0 armed=0 slave_state=0 slave_ch=0 temp_c=INVALID slave_gpio1_v=0.0000 slave_gpio2_v=0.0110 ph=UNCALIBRATED_OR_INVALID tds=UNCALIBRATED_OR_INVALID cal_mask=0x'+x.cal.toString(16).padStart(2,'0')+' all_calibrated='+(x.cal===127?1:0)+' dirty_mask='+x.dirty+' storage_ok=1 relay_mask=0 clean_step='+x.step+'\nBATCH STATUS '+JSON.stringify(x.batch)+'\nCLEAN STATUS '+JSON.stringify(clean)+'\nUSB MASTER '+[x.boot,x.seq,x.sync,x.profiles,x.wash,x.capture?1:0,x.capture||0].join(' ');
 }
 const [prefix,boot,n,id,...parts]=line.split(' '),cmd=parts.join(' ');
 if(prefix!=='gw'||boot!==x.boot||+n!==++x.seq||!/^\w{32}$/.test(id)||line.length>=128)throw Error(line);
 commands.push(cmd);
 if(cmd.startsWith('clean profile 3 '))x.wash=1;
 if(cmd==='clean start 7')x.step='route';
 if(cmd==='clean route 1')x.step=x.simulateSoak?'settle':'verify';
 if(cmd==='clean verify 1'){x.step='complete';x.dirty=0}
 if(cmd==='clean reset'){x.step='idle';x.wash=0}
 if(parts[1]==='profile')x.profiles|=({no2:1,no3:2,nh3:4})[parts[0]]||0;
 if(cmd.startsWith('batch start ')){
  const mask=parts[2]==='scheduled'?7:+parts[3];
  x.dirty=7;Object.assign(x.batch,{state:1,mask,batch_id:'abc123',route_pending:mask===7?3:mask===1?1:mask===2?2:3});
 }
 if(cmd==='batch route 2')Object.assign(x.batch,{route_pending:0,owner:2,work:1,no3:'confirm_sample'});
 return 'GW ACK '+JSON.stringify({version:1,seq:x.seq,boot_id:boot,request_id:id,accepted:true,reason:'accepted'});
}
Object.defineProperty(navigator,'serial',{value:{requestPort:async({filters})=>{
 const info=filters[0],master=info.usbProductId===0x7523;
 let c;
 return {getInfo:()=>info,open:async function(){
  this.readable=new ReadableStream({start(ctrl){
   c=ctrl;if(!master)board.drop=()=>ctrl.close();
   board[master?'fromMaster':'fromSlave']=line=>ctrl.enqueue(new TextEncoder().encode(line+'\n'));
  }});
  this.writable=new WritableStream({write(data){
   const reply=new TextEncoder().encode(respond(master,new TextDecoder().decode(data).trim())+'\r\n');
   c.enqueue(reply.slice(0,23));c.enqueue(reply.slice(23));
  }});
 },close:async()=>{}};
}}});
`;
const batchCommon=String.raw`
(async()=>{
 const check=(v,k)=>{if(!v)throw Error(k+' | '+$('runPrompt').textContent+' | '+$('runInfo').textContent+' | '+commands.join(','))};
 const tick=(ms=30)=>new Promise(r=>setTimeout(r,ms));
 function click(id){check($(id)&&!$(id).disabled,'disabled '+id);$(id).click()}
 async function accept(id){click(id);click('verified');click('confirm');await tick()}
 check(!$('workflow').hidden&&!wire.length,'no auto-open');
 await accept('runMaster');await accept('runSlave');await tick(2500);
 check($('runUsb').textContent==='2/2 USB'&&$('runStart').disabled,'two USB probes');
 check(!wire.some(l=>l!=='usb status'),'read only until STOP');
 click('runSync');await tick();
 check(board.sync&&!$('runLoad').disabled,'STOP handshake');
 $('runSettings').open=true;
 for(const el of $('runInputs').querySelectorAll('input'))el.value='500';
`;
const batchEnd=String.raw`
 document.body.textContent='DUAL_TEST_OK';
})().catch(e=>document.body.textContent='DUAL_FAILED '+e.stack);
`;
test('NO2 explains both locks and shows the rinse pause without sending commands',{skip:!chrome},()=>{
 runPage(batchPage,batchPorts,batchCommon+String.raw`
 document.querySelector('[data-mask="1"]').click();
 $('wb_dose1').value='5';$('wb_dose2').value='5';
 await accept('runLoad');await accept('runLoadClean');
 check(!$('runNeeds').hidden&&$('runNeedsList').children.length===2,'both reasons visible');
 check($('runNeedsList').textContent.includes('CH1, CH2')&&$('runNeedsList').textContent.includes('Rửa cả 3 ly'),'actionable hints');
 check($('runStart').disabled&&!$('runClean').disabled,'profiles do not prove calibration or cleaning');
 board.simulateSoak=true;
 await accept('runClean');await accept('runConfirm');
 check(!$('runSoak').hidden&&$('runConfirm').hidden,'no prompt during soak');
 await tick(1300);
 check($('runSoakBar').value>=1&&commands.at(-1)==='clean route 1','countdown is display only');
 board.step='fault';await tick(1050);
 check($('runSoak').hidden&&$('runNeeds').textContent.includes('gián đoạn')&&$('runStart').disabled,'aborted rinse');
`+batchEnd,'#manual');
});
test('Manual USB workflow checks rinse, calibration, selected assay and stale prompts',{skip:!chrome},()=>{
 runPage(batchPage,batchPorts,batchCommon+String.raw`
 check($('runStart').disabled&&$('runClean').disabled,'no blind starts');
 $('wb_fill').value=9900;click('runLoadClean');check(!commands.length,'reject excessive rinse');$('wb_fill').value=500;
 await accept('runLoadClean');await accept('runClean');
 check(commands.at(-1)==='clean start 7'&&!$('runConfirm').hidden,'wait before rinse');
 await accept('runConfirm');await accept('runConfirm');await accept('runReset');
 document.querySelector('[data-mask="2"]').click();await accept('runLoad');
 check(commands.at(-1)==='no3 profile 0 500 500 500 500 500 500'&&$('runStart').disabled,'no calibration');
 board.cal=28;await tick(1100);await accept('runStart');
 check(commands.at(-1)==='batch start manual 2'&&!$('runConfirm').hidden,'only NO3');
 await accept('runConfirm');
 check(commands.at(-1)==='batch route 2'&&$('runPrompt').textContent.includes('5 mL'),'sample');
 click('runConfirm');board.batch.no3='mix1';click('verified');click('confirm');await tick();
 check(commands.at(-1)==='batch route 2','stale step denied');
 click('runConfirm');click('stopNow');await tick();
 check(wire.includes('stop')&&!$('dlg').open,'STOP from modal');
`+batchEnd,'#manual');
});
test('Local daily USB start runs once for 3 assays and never confirms a step',{skip:!chrome},()=>{
 runPage(batchPage,batchPorts,batchCommon+String.raw`
 board.cal=127;board.dirty=0;
 document.querySelector('[data-view=schedule]').click();
 $('runTime').value='11:00';click('runAdd');
 check($('runEnable').disabled,'no profiles');
 await accept('runLoad');check(board.profiles===7,'load all profiles');
 await accept('runEnable');
 check(!commands.some(c=>c.startsWith('batch')),'not yet');
 board.now+=1000;await tick(600);
 check(commands.filter(c=>c.startsWith('batch')).join()==='batch start scheduled','one scheduled request');
 check(!$('runConfirm').hidden&&$('runNext').textContent.includes('24/12'),'supervised, next day');
 board.drop();await tick();
 check($('runArmed').textContent==='Đang tắt'&&wire.at(-1)==='stop','port loss cancels');
`+batchEnd,'#manual');
});
test('Scheduled USB skips a missed slot and requires fresh calibration at dispatch',{skip:!chrome},()=>{
 runPage(batchPage,batchPorts,batchCommon+String.raw`
 board.cal=127;board.dirty=0;
 await accept('runLoad');
 for(const t of ['11:00','11:01']){$('runTime').value=t;click('runAdd')}
 await accept('runEnable');
 board.cal=3;board.now+=1000;await tick(400);
 check(!commands.some(c=>c.startsWith('batch')),'live calibration gate');
 check($('runArmed').textContent==='Đang tắt','disarm after fresh preflight failure');
 board.cal=127;await tick(1000);await accept('runEnable');
 board.now+=80000;await tick(300);
 check(!commands.some(c=>c.startsWith('batch')),'no catching up');
`+batchEnd,'#schedule');
});
test('USB image confirmation requires the matching camera frame and operator',{skip:!chrome},()=>{
 runPage(batchPage,batchPorts,batchCommon+String.raw`
 board.cal=3;board.dirty=0;
 document.querySelector('[data-mask="1"]').click();
 await accept('runLoad');await accept('runStart');
 Object.assign(board.batch,{route_pending:0,work:2,owner:1,no2:'image'});
 await tick(1000);await accept('runConfirm');
 check(commands.at(-1)==='batch optical 1','optical readiness');
 board.capture=11;
 board.fromMaster('BATCH IMAGE {"batch_id":"abc123","analyte":"NO2","capture_id":11}');
 await tick(950);
 check($('runConfirm').hidden,'cannot accept before frame');
 const canvas=document.createElement('canvas');canvas.width=160;canvas.height=120;
 const bytes=Uint8Array.from(atob(canvas.toDataURL('image/jpeg').split(',')[1]),c=>c.charCodeAt(0));
 function jpeg(id){
  board.fromSlave('CAM BEGIN '+id+' 1 160 120 '+bytes.length+' '+crc32(bytes).toString(16).padStart(8,'0'));
  for(let j=0;j<bytes.length;j+=32)board.fromSlave('CAM DATA '+id+' '+j+' '+Array.from(bytes.slice(j,j+32),b=>b.toString(16).padStart(2,'0')).join(''));
  board.fromSlave('CAM END '+id);
 }
 jpeg(10);await tick(100);check($('runImage').hidden,'wrong capture');
 jpeg(11);
 for(let i=0;i<30&&$('runImage').hidden;i++)await tick();
 check(!$('runImage').hidden,'matching JPEG decoded '+$('runLog').textContent.slice(0,160));
 check(commands.at(-1)==='batch optical 1','no automatic image confirmation');
 await accept('runConfirm');check(commands.at(-1)==='batch image 1 11','matching JPEG');
`+batchEnd,'#manual');
});

// Calibrate drops without changing any of the old µL rows.
const withDrops=String.raw`
const records=Array(7).fill(null);
function dropRows(){
 return records.map((r,i)=>'DROP CH'+(i+1)+' '+(r||[0,0,0,0,0,0]).join(' ')).join('\n')+'\n';
}
const previousAnswer=answer;
answer=(cmd,master)=>{
 if(cmd==='cal list')return dropRows()+previousAnswer(cmd,master);
 if(cmd.startsWith('cal drops ')){
  const [n,a,x,,,b,y,,,c,z]=cmd.split(' ').slice(2).map(Number);
  records[n-1]=[a,x,b,y,c,z];
  return 'CAL DROPS VERIFIED';
 }
 return previousAnswer(cmd,master);
};
`;
test('Seven drop calibrations use isolated drafts and independent counts on COM8',{skip:!chrome},()=>{
 runPage(html,fake+withDrops,String.raw`
 (async()=>{
  const check=(v,k)=>{if(!v)throw Error(k+' '+calNote+' '+$('feedback').textContent+' '+sent.slice(-4).join(','))};
  const tick=()=>new Promise(r=>setTimeout(r,30));
  function click(id){check($(id)&&!$(id).disabled,'disabled '+id);$(id).click()}
  check(view==='dose'&&countDrops&&!sent.length,'entrance');
  click('usbBtn');click('isolated');click('portSelect');await tick();
  click('slaveLink');click('slaveIsolated');click('pickSlave');await tick();
  await readCal();
  check(calTable?.drops.length===7&&!calTable.drops[0].verified,'initial table');
  for(let i=1;i<=7;i++){
   document.querySelector('[data-ch="'+i+'"]').click();
   const form=$('entry');
   const fill=values=>{
    for(const [k,v] of Object.entries(values))form.elements[k].value=String(v);
    form.elements.lo.dispatchEvent(new Event('input',{bubbles:true}));
   };
   fill({lo:250,lo1:3,lo2:3,lo3:3,hi:1250,hi1:13,hi2:13,hi3:13,check:750,measured:10,target:5});
   check($('writeCal').disabled,'unverified check');
   fill({measured:8,lo2:3.4});check($('writeCal').disabled,'fraction');
   fill({lo2:4});check($('writeCal').disabled,'scatter');
   fill({lo2:3,target:2});check($('writeCal').disabled,'extrapolation');
   fill({target:5});check($('feedback').textContent.includes('450 ms'),'lookup');
   click('writeCal');click('calConfirmed');click('commitCal');await tick();
   check(calTable?.mask===0&&calTable.drops[i-1].verified&&logs.length===i,'drop save '+i);
  }
  document.querySelector('[data-unit="ml"]').click();
  check(!$('entry').elements.lo.value&&!countDrops,'never interpret counts as volume');
  check(sent.filter(x=>x.startsWith('cal drops ')).length===7&&!sent.some(x=>/pulse|cal fit|cal verify/.test(x)),'no other commands');
  document.body.textContent='DUAL_TEST_OK';
 })().catch(e=>document.body.textContent='DUAL_FAILED '+e.stack);
`,'#drops');
});
const withDropWorkflow=String.raw`
const prev=respond;
board.dropMask=3;board.staged=0;
respond=(isMaster,line)=>{
 const data=prev(isMaster,line);
 if(line==='usb status'){
  if(isMaster)return data.replace('USB MASTER ','USB DROPS '+board.dropMask+' '+board.staged+'\nUSB MASTER ');
  const rows=Array.from({length:7},(_,i)=>'DROP CH'+(i+1)+' '+((board.dropMask&(1<<i))?(i?'300 2 1500 14 900 8':'250 3 1250 13 750 8'):'0 0 0 0 0 0')).join('\n');
  return rows+'\n'+data;
 }
 if(line.includes(' no2 drops ')){board.staged=1;board.profiles=1}
 return data;
};
`;
test('NO2 requires calibrated drops for CH1 and CH2 and routes the two distinct counts',{skip:!chrome},()=>{
 runPage(batchPage,batchPorts+withDropWorkflow,batchCommon+String.raw`
 check(dropsModeSelected(),'NO2 drop tab');
 function dropsModeSelected(){return $('runDoseUnit').value==='drops'&&!$('dropPanel').hidden&&$('wb_drops3').parentElement.hidden}
 board.dirty=0;
 function setDose(i,n){
  const el=$('wb_drops'+i);el.value=n;el.dispatchEvent(new Event('input',{bubbles:true}));
 }
 setDose(1,2);setDose(2,7);click('runLoad');
 check(!$('dlg').open&&!commands.length,'out of range');
 setDose(1,5);await accept('runLoad');
 check(commands.at(-1)==='no2 drops 0 500 5 7 500 500'&&!$('runStart').disabled,'distinct counts');
 check($('dropHint1').textContent.includes('450 ms')&&$('dropHint2').textContent.includes('800 ms'),'independent curves');
 setDose(2,8);check($('runStart').disabled,'old profile invalidated');
 await accept('runLoad');await accept('runStart');
 check(commands.at(-1)==='batch start manual 1'&&!$('runConfirm').hidden,'NO2 only');
`+batchEnd,'#no2');
});

const sharedPorts=batchPorts+String.raw`
const baseReply=respond,drops=Array(7).fill(null),volumes=Array(7).fill(null);
let opens=0;
const fakeRequestPort=navigator.serial.requestPort;
navigator.serial.requestPort=(...args)=>{opens++;return fakeRequestPort(...args)};
function dropLines(){
 return drops.map((row,i)=>'DROP CH'+(i+1)+' '+(row||[0,0,0,0,0,0]).join(' ')).join('\n')+'\n';
}
respond=(master,line)=>{
 if(line==='usb status'){
  const data=baseReply(master,line);
  const mask=drops.reduce((m,r,i)=>r?m|(1<<i):m,0);
  return master?data.replace('USB MASTER ','USB DROPS '+mask+' '+(board.staged||0)+'\nUSB MASTER '):dropLines()+data;
 }
 if(!master&&line.startsWith('cal ')){
  wire.push(line);
  if(line==='cal list'){
   const rows=volumes.map((r,i)=>{
    const [a,x,b,y,c,z]=r||[0,0,0,0,0,0];
    return 'CAL CH'+(i+1)+(r?' verified':' unverified')+' lo_ms='+a+' lo_ul='+x+' hi_ms='+b+' hi_ul='+y+' check_ms='+c+' check_ul='+z+' draft=0';
   });
   return dropLines()+'CAL mask=0x'+board.cal.toString(16).padStart(2,'0')+' storage=ready\n'+rows.join('\n');
  }
  const [ch,a,x,,,b,y,,,c,z]=line.split(' ').slice(2).map(Number);
  if(line.startsWith('cal drops ')){
   drops[ch-1]=[a,x,b,y,c,board.badReadback?z+1:z];
   return 'CAL DROPS VERIFIED';
  }
  if(line.startsWith('cal fit ')){
   board.fit=[a,x,b,y];return board.delay?'':'CAL FITTED verify_required';
  }
  if(line.startsWith('cal verify ')){
   volumes[ch-1]=[...board.fit,a,x];board.cal|=1<<(ch-1);return 'CAL VERIFIED';
  }
 }
 if(master&&line.startsWith('calpulse ')){
  wire.push(line);board.dirty=7;return 'SERVICE PULSE ACCEPTED not measured';
 }
 if(master&&line.includes(' no2 drops ')){board.staged=1;board.profiles=1}
 return baseReply(master,line);
};
`;
const pumpCommon=batchCommon+String.raw`
 function fill(values){
  for(const [k,v] of Object.entries(values))$('pc_'+k).value=String(v);
  $('pc_lo').dispatchEvent(new Event('input',{bubbles:true}));
 }
 function channel(n){document.querySelector('[data-pump="'+n+'"]').click()}
 function dose(n,v){const el=$('wb_drops'+n);el.value=v;el.dispatchEvent(new Event('input',{bubbles:true}))}
 const first={lo:250,lo1:3,lo2:3,lo3:3,hi:1250,hi1:13,hi2:13,hi3:13,check:750,measured:8};
 const other={lo:300,lo1:2,lo2:2,lo3:2,hi:1500,hi1:14,hi2:14,hi3:14,check:900,measured:8};
`;
test('One USB page calibrates CH1 and CH2, rinses and starts NO2 without reopening either port',{skip:!chrome},()=>{
 runPage(batchPage,sharedPorts,pumpCommon+String.raw`
 check($('pumpSetup').open&&!document.querySelector('#workflow a[target]'),'inline calibration');
 dose(1,5);dose(2,7);
 fill({...first,lo2:4});check($('pumpSave').disabled,'scatter');
 fill({lo2:3,measured:8.2});check($('pumpSave').disabled,'whole drops only');
 fill({measured:8});
 channel(2);check(!$('pc_lo').value,'separate draft');
 channel(1);check($('pc_lo1').value==='3','draft restored');
 click('try_lo');click('verified');
 $('pumpOffLevel').value='LOW';$('pumpOffLevel').onchange();
 check($('confirm').disabled&&!wire.some(l=>l.startsWith('calpulse')),'wrong OFF level');
 $('pumpOffLevel').value='HIGH';$('pumpOffLevel').onchange();click('confirm');await tick();
 check($('pumpSave').disabled&&$('try_hi').disabled&&!$('runStop').disabled&&$('runSlave').disabled,'interlock while pulsing');
 await tick(750);
 check(wire.filter(l=>l.startsWith('calpulse')).join()==='calpulse 1 250','exactly one pulse');
 await accept('pumpSave');
 check($('pumpNotice').textContent.includes('đọc lại CH1')&&$('pumpSave').disabled,'checked CH1 '+$('pumpNotice').textContent);
 click('showPumpSetup');check($('pumpTitle').textContent.startsWith('CH2'),'next missing');
 fill(other);await accept('pumpSave');
 check($('pumpCount').textContent.includes('2/7')&&$('dropHint2').textContent.includes('800 ms'),'checked CH2');
 check(wire.filter(l=>l.startsWith('cal drops')).join()==='cal drops 1 250 3 3 3 1250 13 13 13 750 8,cal drops 2 300 2 2 2 1500 14 14 14 900 8','independent measurements');
 await accept('runLoadClean');await accept('runClean');
 check(!$('pumpSetup').open&&$('pumpSave').disabled,'show rinse controls');
 await accept('runConfirm');await accept('runConfirm');await accept('runReset');
 await accept('runLoad');await accept('runStart');
 check(opens===2&&commands.slice(-2).join()==='no2 drops 0 500 5 7 500 500,batch start manual 1','same USB session');
`+batchEnd,'#no2');
});
test('Integrated calibration retains seven drafts and rejects mismatched COM8 readback',{skip:!chrome},()=>{
 runPage(batchPage,sharedPorts,pumpCommon+String.raw`
 for(let ch=1;ch<=7;ch++){channel(ch);fill({...first,lo:250+ch})}
 for(let ch=1;ch<=7;ch++){channel(ch);check(+$('pc_lo').value===250+ch,'restored CH'+ch)}
 fill(first);board.badReadback=true;await accept('pumpSave');
 check($('pumpNotice').textContent.includes('Chưa xác minh')&&$('runStart').disabled,'readback mismatch');
 check(!wire.some(l=>l.startsWith('calpulse'))&&!commands.length,'no motion on save');
`+batchEnd,'#no2');
});
test('Integrated volume calibration keeps drop drafts isolated and cancels verification on STOP',{skip:!chrome},()=>{
 runPage(batchPage,sharedPorts,pumpCommon+String.raw`
 fill(first);
 const change=u=>{$('runDoseUnit').value=u;$('runDoseUnit').onchange()};
 change('ul');check(!$('pc_lo').value,'units isolated');
 click('pumpRead');await tick();
 fill(first);await accept('pumpSave');
 check(board.cal===1&&$('pumpNotice').textContent.includes('đọc lại CH1'),'verified volume');
 change('drops');check($('pc_lo1').value==='3'&&!drops[0],'no drop calibration from volume');
 change('ul');channel(2);fill(other);board.delay=true;
 click('pumpSave');click('verified');click('confirm');await tick();
 check(wire.at(-1).startsWith('cal fit 2 '),'pending fit');
 click('runStop');await tick();
 board.fromSlave('CAL FITTED verify_required');await tick();
 check(!wire.some(l=>l.startsWith('cal verify 2 '))&&board.cal===1&&opens===2,'cancel subsequent writes');
`+batchEnd,'#no2');
});
