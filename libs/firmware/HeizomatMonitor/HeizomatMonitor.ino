// HEIZOMAT MONITOR 0.2.5 RC10 - AtomS3U K125. Additional alarm only.
#include <Arduino.h>
#include <ESP_I2S.h>
#include <WiFi.h>
#include <WebServer.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_attr.h>
#include <esp_sntp.h>
#include "DailyRestart.h"
#include <atomic>
#include <time.h>
#include "DeviceConfig.h"
#include "TrustRoots.h"
#include "SymconTrustRoots.h"
#include <mbedtls/error.h>
#include "StatusView.h"
#include "UpdateSafety.h"
#include "SymconCore.h"
#include "WifiRecovery.h"
#include "LedStatus.h"
#include <esp32-hal-rmt.h>
#include "ProcessSafety.h"
#include <mbedtls/md.h>
#include <mbedtls/base64.h>

constexpr const char* VERSION="0.2.5-RC10";
constexpr int MIC_CLK=39,MIC_DATA=38,BTN=41,LED_PIN=35;
constexpr uint32_t FRAME_MS=20;
constexpr uint32_t MAX_AUDIO_GAP=200;
constexpr uint64_t validEpoch=1700000000;
hm::DeviceConfig cfg;
hm::Outbox outbox;
Preferences nvs;
WebServer web(80);
I2SClass mic;
std::atomic<QueueHandle_t> notices{nullptr};
TaskHandle_t audioHandle=nullptr,pushHandle=nullptr,supervisorHandle=nullptr,ledHandle=nullptr;
QueueHandle_t pushJobs=nullptr,pushResults=nullptr;
struct PushResult {uint32_t id=0;int code=0,tlsError=0;uint32_t retrySec=0;bool accepted=false,sym=false;char keyFingerprint[17]{};};
struct NetJob {hm::Notice notice{};hm::SymFrame frame{};hm::SymConfig config{};bool sym=false;};
hm::SymConfig symCfg;
hm::SymConfigGuard symGuard;
uint64_t nextSymConfigCheck=0;
uint32_t symConfigReadErrors=0,symAuthErrors=0,symLocalErrors=0,symAckErrors=0;
char symKeyFingerprint[17]{};
hm::SymJournal symJournal;
hm::SymSchedule symSchedule;
bool symInFlight=false,symJournalOK=true,symConfigOK=true;
uint64_t symStarted=0;
uint32_t symAttempts=0,symAccepted=0;
uint32_t symSeq=0,symPauseEpoch=0,pushPauseEpoch=0;
int symHttp=0,symTlsError=0;
String symStatus="Noch kein Lebenszeichen";
uint32_t inFlight=0,lastTestAccepted=0;
uint64_t pushStarted=0;
uint64_t repeatDue=0;
bool otaStarted=false,otaReady=false;
hm::ImageTransfer otaImage;
uint64_t otaLastWrite=0;
bool queueWritable=true,deliveryDegraded=false,backoffServer=false;
bool restoredIncident=false,restoredMicFault=false;
std::atomic<uint32_t> mainBeatSec{0},ledBeatSec{0};
std::atomic<uint8_t> ledDesired{uint8_t(hm::LedState::Boot)};
std::atomic<bool> ledDriverOK{false};
RTC_NOINIT_ATTR volatile uint32_t retainedRiskPhase;
RTC_NOINIT_ATTR volatile uint32_t retainedPlannedRestart;
constexpr uint32_t PlannedRestartMagic=0x485a0530;
bool plannedBoot=false;
uint32_t lastDailyAttemptEpoch=0;
bool dailyStorageOK=true;
uint64_t dailyQuietSince=0,nextDailyCheck=0;
std::atomic<uint32_t> lastNtpSyncSec{0};
const char* dailyStatus="Warte auf 05:30 (MEZ/MESZ)";
struct RiskGuard {
 uint32_t before;
 explicit RiskGuard(hm::RiskPhase phase):before(retainedRiskPhase){retainedRiskPhase=uint32_t(phase);}
 ~RiskGuard(){retainedRiskPhase=before;}
};
uint64_t radioHoldUntil=0,webHoldUntil=0,nextRadioStart=0,audioStartedAt=0;
bool radioStarted=false,webListening=false,configIntact=true;
uint32_t radioModeFailures=0;
portMUX_TYPE sharedMux=portMUX_INITIALIZER_UNLOCKED;
std::atomic<int> calRequest{0};
std::atomic<uint32_t> queueDrops{0};
std::atomic<bool> latestIncident{false},latestFault{false};
struct CalSummary {
 uint32_t frames=0, tonal=0, errors=0, hz=0, votes=0, pulses=0,targetPulses=0, minTone=0,maxTone=0,minPeriod=0,maxPeriod=0;
 float maxRms=0,meanRms=0;
};
struct AudioStatus {
 uint64_t beat=0,lastGood=0,qualifyingMs=0;
 uint32_t frames=0,errors=0,pulses=0,clipFrames=0;
 uint32_t lengthMs=0,periodMs=0,count=0;
 float rms=0,peakHz=0,wideHz=0,fraction=0;
 bool initialized=false,healthy=false,active=false,hit=false;
 int calibrating=0;
 CalSummary quiet{},alarm{};
};
AudioStatus shared{};
String csrf,apName,bootId;
bool nvsOK=false,storageFault=false,dirty=false,apOn=false,wasConnected=false,restarting=false,bootLoaded=false,autoAPUsed=false;
uint64_t disconnectedSince=0;
uint64_t apUntil=0,rebootAt=0,nextSend=0,lastPrint=0,buttonDown=0,nextStore=0;
bool buttonHandled=false;
uint32_t retryDelay=15000,lastAccepted=0;
int lastHttp=0;
String pushStatus="Noch kein Versand";
hm::FixedNetwork fixedNetwork;
hm::WifiRecovery wifiRecovery;
hm::TransportRecovery transportRecovery;
bool hardwareWatchdogOK=false;
uint32_t transportRepairs=0;
bool wifiConfigApplied=false,fixedApplied=false,networkStorageFault=false,restoreAP=false,disableFixedPending=false;
uint32_t wifiAttempts=0,wifiRadioResets=0,wifiDisconnects=0;
uint64_t nextAutoAP=0;
IPAddress addressOf(const hm::IPv4& a){return IPAddress(a.b[0],a.b[1],a.b[2],a.b[3]);}
hm::IPv4 addressBytes(IPAddress a){hm::IPv4 out;for(unsigned i=0;i<4;i++)out.b[i]=a[i];return out;}
bool fixedWanted(){return !disableFixedPending&&fixedNetwork.matches(cfg.ssid);}
bool wifiReady(){
 if(!radioStarted||wifiRecovery.paused())return false;
 RiskGuard guard(hm::RiskPhase::Radio);
 return WiFi.status()==WL_CONNECTED&&addressBytes(WiFi.localIP()).usable()&&(!(fixedApplied||fixedWanted())||WiFi.localIP()==addressOf(fixedNetwork.ip));
}
void readNetwork(){
 if(!nvsOK||!nvs.isKey("netcfg"))return;
 hm::FixedNetwork v{};
 if(nvs.getBytesLength("netcfg")!=sizeof v||nvs.getBytes("netcfg",&v,sizeof v)!=sizeof v||!v.valid()){networkStorageFault=true;return;}
 fixedNetwork=v;
}
bool writeNetwork(const hm::FixedNetwork& v){
 if(!nvsOK||!v.valid()||nvs.putBytes("netcfg",&v,sizeof v)!=sizeof v)return false;
 hm::FixedNetwork check{};
 return nvs.getBytes("netcfg",&check,sizeof check)==sizeof check&&memcmp(&v,&check,sizeof v)==0;
}
uint64_t ms(){return uint64_t(esp_timer_get_time()/1000);}
void ntpSyncCallback(struct timeval*){uint32_t t=uint32_t(ms()/1000);lastNtpSyncSec.store(t?t:1);}
bool freshDailyClock(uint64_t t){
 uint32_t synced=lastNtpSyncSec.load(),now=uint32_t(t/1000);
 return synced&&now>=synced&&now-synced<=hm::DailySyncMaxSec;
}
void readCrashGuard(){
 const auto why=esp_reset_reason();
 plannedBoot=why==ESP_RST_SW&&retainedPlannedRestart==PlannedRestartMagic;
 retainedPlannedRestart=0;
 const bool warm=why==ESP_RST_SW||why==ESP_RST_PANIC||why==ESP_RST_INT_WDT||why==ESP_RST_TASK_WDT||why==ESP_RST_WDT;
 const auto hold=hm::bootHolds(retainedRiskPhase,warm);
 radioHoldUntil=hold.radio;webHoldUntil=hold.web;
 retainedRiskPhase=uint32_t(hm::RiskPhase::Idle);
}
void bindWeb(){
 if(!radioStarted||wifiRecovery.paused()||hm::holdsActive(ms(),webHoldUntil))return;
 RiskGuard guard(hm::RiskPhase::Web);
 web.begin();webListening=true;
}
bool ledFault(){
 uint32_t t=uint32_t(ms()/1000);
 uint32_t beat=ledBeatSec.load();return t>10&&(!ledHandle||!ledDriverOK.load()||(t>=beat&&t-beat>5));
}

void startHardwareWatchdog(){
 esp_task_wdt_config_t w{};w.timeout_ms=90000;w.idle_core_mask=(1u<<portNUM_PROCESSORS)-1;w.trigger_panic=true;
 esp_err_t e=esp_task_wdt_init(&w);
 if(e==ESP_ERR_INVALID_STATE)e=esp_task_wdt_reconfigure(&w);
 if(e==ESP_OK){if(esp_task_wdt_status(nullptr)!=ESP_OK)e=esp_task_wdt_add(nullptr);}
 hardwareWatchdogOK=e==ESP_OK;
}
void petMain(){
 mainBeatSec.store(uint32_t(ms()/1000));
 if(hardwareWatchdogOK&&esp_task_wdt_reset()!=ESP_OK)hardwareWatchdogOK=false;
}
uint32_t epoch(){time_t t=time(nullptr);return t>=time_t(validEpoch)?uint32_t(t):0;}
AudioStatus snapshot(){portENTER_CRITICAL(&sharedMux);AudioStatus x=shared;portEXIT_CRITICAL(&sharedMux);return x;}
void publish(const AudioStatus& x){portENTER_CRITICAL(&sharedMux);shared=x;portEXIT_CRITICAL(&sharedMux);}
void enqueueAudio(hm::Kind k){
 if(!cfg.armed)return;
 if(k==hm::PUSH_ALARM||k==hm::LOCAL_QUIET)latestIncident.store(k==hm::PUSH_ALARM);
 if(k==hm::PUSH_MIC_FAULT||k==hm::PUSH_MIC_RECOVERY)latestFault.store(k==hm::PUSH_MIC_FAULT);
 hm::Notice v;v.kind=k;v.epoch=epoch();
 QueueHandle_t q=notices.load();
 if(!q||xQueueSend(q,&v,0)!=pdTRUE)queueDrops.fetch_add(1);
}
String randomHex(unsigned bytes){String s;for(unsigned i=0;i<bytes;++i){uint8_t b=esp_random()&255;char h[3];snprintf(h,sizeof h,"%02x",b);s+=h;}return s;}
void calPulse(CalSummary& c,uint32_t len,uint32_t period){
 ++c.pulses;
 if(!c.minTone||len<c.minTone)c.minTone=len;
 if(len>c.maxTone)c.maxTone=len;
 if(period){if(!c.minPeriod||period<c.minPeriod)c.minPeriod=period;if(period>c.maxPeriod)c.maxPeriod=period;}
}
void audioTask(void*){
 hm::Alarm alarm(cfg.alarm);
 hm::PulseGate gate(cfg.tone);
 int16_t pcm[320];
 AudioStatus st;
 uint64_t lastPulse=0,lastRead=0,nextInit=0,calEnd=0,calLastPulse=0;
 hm::AudioHealth health(restoredMicFault);
 hm::PlannedMicGate micGate;
 if(restoredIncident&&cfg.armed)alarm.restoreActive(ms());
 // Independent calibration gate starts at the measurement boundary.
 hm::PulseGate calGate(cfg.tone);
 uint64_t calAcceptedAt=0;
 uint16_t votes[161]{}; // 50 Hz bins, max 3000 frames per calibration
 CalSummary cal{};
 float sumRms=0;
 uint32_t broadOn=0, broadOff=0,broadPeak=0;
 for(;;){
  uint64_t t=ms();
  st.beat=t;
  int req=calRequest.load();
  if(req>=1&&req<=2&&!cfg.armed&&!st.calibrating){
   calRequest.store(req+2);
   st.calibrating=req;cal={};memset(votes,0,sizeof votes);sumRms=0;
   broadOn=broadOff=broadPeak=0;calLastPulse=0;calGate.reset();calAcceptedAt=0;calEnd=t+45000;
  }
  if(st.calibrating && t>=calEnd){
   for(unsigned i=0;i<161;i++)if(votes[i]>cal.votes){cal.votes=votes[i];cal.hz=i*50;}
   cal.meanRms=cal.frames?sumRms/cal.frames:0;
   if(st.calibrating==1)st.quiet=cal;else st.alarm=cal;
   st.calibrating=0;publish(st);calRequest.store(0);
  }
  if(!st.initialized && t>=nextInit){
   mic.setPinsPdmRx(MIC_CLK,MIC_DATA);
   mic.setTimeout(150);
   st.initialized=mic.begin(I2S_MODE_PDM_RX,16000,I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_MONO);
   nextInit=t+5000;lastRead=0;
   // A partially initialized channel must not be allocated again on the next attempt.
   // Detect a failed cleanup and let the main task retain/notify the fault before restart.
   if(!st.initialized&&mic.rxChan()!=nullptr){
    if(!mic.end()){st.beat=0;publish(st);vTaskSuspend(nullptr);}
   }
  }
  size_t got=0;
  if(st.initialized)got=mic.readBytes((char*)pcm,sizeof pcm);
  t=ms();st.beat=t;
  bool bad=(got!=sizeof pcm);
  if(!bad){
   bool clipped=false;bad=!hm::frameIntegrity(pcm,320,clipped);
   if(clipped)++st.clipFrames;
  }
  if(lastRead && t-lastRead>MAX_AUDIO_GAP)bad=true;
  lastRead=t;
  auto hs=health.update(t,!bad);
  st.healthy=hs.usable;
  auto events=micGate.update(t,plannedBoot&&!restoredMicFault,hs.fault,hs.recovered);
  if(events.fault)enqueueAudio(hm::PUSH_MIC_FAULT);
  if(events.recovered)enqueueAudio(hm::PUSH_MIC_RECOVERY);
  if(bad){
   ++st.errors; if(st.calibrating)++cal.errors;
   gate.reset();calGate.reset();alarm.dataGap(t,hs.preserve);
   if(!hs.preserve)lastPulse=0;
   broadOn=broadOff=broadPeak=0;calLastPulse=0;
   st.hit=false;
   // Reinitialize persistently failing input; never infer quiet from missing data.
   if(st.initialized && hs.reinit && t>=nextInit){
    if(!mic.end()){Serial.println("I2S-Abbau fehlgeschlagen; gesicherter Wiederanlauf.");st.beat=0;publish(st);vTaskSuspend(nullptr);}
    st.initialized=false;nextInit=t+1000;
   }
   st.active=alarm.isActive();st.count=alarm.count();st.qualifyingMs=alarm.elapsed(t);publish(st);vTaskDelay(pdMS_TO_TICKS(20));continue;
  }
  st.lastGood=t;
  ++st.frames;
  hm::Frame f=hm::analyse(pcm,320,cfg.tone);
  st.rms=f.rms;st.peakHz=f.peakHz;st.fraction=f.fraction;st.hit=f.match;
  if(st.healthy){
   // During audio recovery do not allow missing frames to shorten the quiet-reset interval.
   if(alarm.tick(t)==hm::QUIET)enqueueAudio(hm::LOCAL_QUIET);
   if(gate.frame(f.match)){
    uint64_t interval=lastPulse?t-lastPulse:0;
    st.lengthMs=gate.lastFrames*FRAME_MS;
    st.periodMs=uint32_t(std::min<uint64_t>(interval,UINT32_MAX));
    if(!lastPulse||interval>=cfg.alarm.minInterval){
     ++st.pulses;lastPulse=t;
     if(alarm.pulse(t)==hm::ALARM)enqueueAudio(hm::PUSH_ALARM);
    }
   }
  }else{gate.reset();alarm.dataGap(t,hs.preserve);}
  st.active=alarm.isActive();st.count=alarm.count();st.qualifyingMs=alarm.elapsed(t);
  if(st.calibrating || (!cfg.armed && st.frames%25==0)){
   hm::Frame b=hm::broad(pcm,320);
   st.wideHz=b.peakHz;
   if(st.calibrating){
    ++cal.frames;sumRms+=b.rms;cal.maxRms=std::max(cal.maxRms,b.rms);
    if(calGate.frame(f.match)&&(!calAcceptedAt||t-calAcceptedAt>=cfg.alarm.minInterval)){++cal.targetPulses;calAcceptedAt=t;}
    uint32_t hz=uint32_t(b.peakHz);
    bool tonal=b.rms>=cfg.tone.minRms&&b.fraction>=.35f&&hz>=200&&hz<=7600;
    if(tonal){
     ++cal.tonal;++votes[hz/50];
     if(!broadOn){broadPeak=hz;broadOn=1;broadOff=0;}
     else if(abs(int(hz)-int(broadPeak))<=100){++broadOn;broadOff=0;}
     else{broadOn=1;broadOff=0;broadPeak=hz;}
    }else if(broadOn && ++broadOff>=3){
     if(broadOn>=2 && broadOn<=500){
      uint64_t end=t-60;uint32_t period=calLastPulse?uint32_t(end-calLastPulse):0;
      calPulse(cal,broadOn*FRAME_MS,period);calLastPulse=end;
     }
     broadOn=broadOff=broadPeak=0;
    }
   }
  }
  if(st.frames%5==0||st.hit||st.active)publish(st);
  // I2S blocks until a frame is available. Yield even if buffered.
  vTaskDelay(pdMS_TO_TICKS(1));
 }
}
bool saveSymConfig(const hm::SymConfig& c){
 if(!nvsOK||!hm::scValid(c)||nvs.putBytes("scfg",&c,sizeof c)!=sizeof c)return false;
 hm::SymConfig check{};
 return nvs.getBytes("scfg",&check,sizeof check)==sizeof check&&memcmp(&c,&check,sizeof c)==0;
}
void flagSymJournalFault(){
 symJournalOK=false;
 // A rare journal error must not disappear merely because of a soft reboot.
 if(nvsOK)nvs.putBool("sjbad",true);
}
bool saveSymJournal(){
 if(!symJournalOK||!nvsOK||nvs.putBytes("sjournal",&symJournal,sizeof symJournal)!=sizeof symJournal){flagSymJournalFault();return false;}
 hm::SymJournal check{};
 if(nvs.getBytes("sjournal",&check,sizeof check)!=sizeof check||memcmp(&symJournal,&check,sizeof check)!=0){flagSymJournalFault();return false;}
 return true;
}
bool saveConfig(const hm::DeviceConfig& c){
 if(!nvsOK||!hm::valid(c))return false;
 if(nvs.putBytes("cfg",&c,sizeof c)!=sizeof c)return false;
 hm::DeviceConfig check{};
 return nvs.getBytes("cfg",&check,sizeof check)==sizeof check&&memcmp(&c,&check,sizeof c)==0;
}
bool saveOutbox(){
 if(!dirty)return true;
 if(!configIntact)return false;
 if(!nvsOK||!queueWritable||nvs.putBytes("queue",&outbox,sizeof outbox)!=sizeof outbox){storageFault=true;nextStore=ms()+10000;return false;}
 hm::Outbox check{};
 if(nvs.getBytes("queue",&check,sizeof check)!=sizeof check||memcmp(&outbox,&check,sizeof check)!=0){storageFault=true;nextStore=ms()+10000;return false;}
 dirty=false;nextStore=0;return true;
}
bool addNotice(hm::Kind kind,uint32_t tm){
 bool ok=true;
 if(kind==hm::PUSH_ALARM){
  if(!outbox.incidentActive){
   repeatDue=0;
   if(!backoffServer)nextSend=std::min(nextSend,ms()+2000);
   // Persistent cumulative alarm count for the independent Symcon path.
   // No flash write for heartbeats. Keep a failed Pushover queue independent.
   if(symCfg.enabled){symJournal.alarm(tm);saveSymJournal();}
  }
  ok=outbox.startAlarm(tm);
 }
 else if(kind==hm::LOCAL_QUIET){outbox.endAlarm();repeatDue=0;}
 else if(kind==hm::PUSH_MIC_FAULT)ok=outbox.startMicFault(tm);
 else if(kind==hm::PUSH_MIC_RECOVERY)ok=outbox.endMicFault(tm);
 else ok=outbox.add(kind,tm);
 dirty=true;
 if(!ok)pushStatus="Warteschlange voll; Ereignisverlust sichtbar";
 return ok;
}
void drainNotices(){
 if(!configIntact)return;
 hm::Notice n;
 QueueHandle_t q=notices.load();
 while(q&&xQueueReceive(q,&n,0)==pdTRUE)addNotice(n.kind,n.epoch);
 uint32_t drops=queueDrops.exchange(0);
 if(drops){
  outbox.lose(drops);dirty=true;if(symCfg.enabled)flagSymJournalFault();
  // Normally the queue is drained long before full. If an event was dropped,
  // keep the most recent incident state and record the lost event count.
  if(cfg.armed&&latestIncident.load()!=bool(outbox.incidentActive)){
   if(latestIncident.load())addNotice(hm::PUSH_ALARM,epoch());else addNotice(hm::LOCAL_QUIET,epoch());
  }
  if(cfg.armed&&latestFault.load()!=bool(outbox.micFaultActive)){
   if(latestFault.load())outbox.startMicFault(epoch());else outbox.endMicFault(epoch());
  }
 }
 if(dirty&&ms()>=nextStore)saveOutbox();
}
void loadState(){
 nvsOK=nvs.begin("heizomat",false);
 dailyStorageOK=nvsOK;
 if(nvsOK&&nvs.isKey("dailyreset")){
  lastDailyAttemptEpoch=nvs.getUInt("dailyreset",UINT32_MAX);
  if(lastDailyAttemptEpoch==UINT32_MAX||!hm::berlinTime(lastDailyAttemptEpoch).day)dailyStorageOK=false;
 }
 if(nvsOK){symPauseEpoch=nvs.getUInt("scpause",0);pushPauseEpoch=nvs.getUInt("ppause",0);if(nvs.getBool("sjbad",false))symJournalOK=false;}
 // Preserve the alternative reporting channel during a watchdog quarantine.
 if(pushPauseEpoch)deliveryDegraded=hm::scPauseActive(pushPauseEpoch,epoch(),ms());
 if(nvsOK&&nvs.isKey("scfg")){
  hm::SymConfig c{};
  if(nvs.getBytesLength("scfg")==sizeof c&&nvs.getBytes("scfg",&c,sizeof c)==sizeof c&&hm::scValid(c)){symCfg=c;symGuard.remember(c);}
  else symConfigOK=false;
 }else if(nvsOK)symGuard.remember(symCfg);
 else symConfigOK=false;
 if(nvsOK&&nvs.isKey("sjournal")){
  hm::SymJournal j{};
  if(nvs.getBytesLength("sjournal")==sizeof j&&nvs.getBytes("sjournal",&j,sizeof j)==sizeof j&&j.valid())symJournal=j;
  else symJournalOK=false;
 }
 bool cfgExists=nvsOK&&nvs.isKey("cfg");
 bool priorData=nvsOK&&(nvs.isKey("queue")||nvs.isKey("scfg")||nvs.isKey("sjournal")||nvs.isKey("netcfg"));
 configIntact=nvsOK;
 if(cfgExists){
  hm::DeviceConfig c{};
  if(nvs.getBytesLength("cfg")==sizeof c&&nvs.getBytes("cfg",&c,sizeof c)==sizeof c&&hm::valid(c))cfg=c;
  else configIntact=false;
 }else if(priorData)configIntact=false; // not a fresh installation
 if(!cfg.admin[0]){
  String pw=randomHex(8);pw.toCharArray(cfg.admin,sizeof cfg.admin);
  // A damaged or missing config with existing state is not a factory reset.
  if(configIntact&&!cfgExists&&!saveConfig(cfg))configIntact=false;
 }
 if(!configIntact)storageFault=true;
 if(nvsOK&&nvs.isKey("queue")){
   size_t bytes=nvs.getBytesLength("queue");hm::Outbox q;
   bool legacy=bytes==hm::LEGACY_QUEUE_SIZE;
   if((legacy||bytes==sizeof q)&&nvs.getBytes("queue",&q,bytes)==bytes&&q.valid()){
     if(legacy)q.migrateLegacy();
     outbox=q;dirty=configIntact&&(legacy||outbox.count>0);
     if(configIntact)for(unsigned i=0;i<outbox.count;++i)outbox.items[i].bootDelayed=1;
     bootLoaded=true;
   }else{storageFault=true;queueWritable=false;outbox=hm::Outbox{};}
 }
 if(!nvsOK)storageFault=true;
 if(hm::mayDiscardStoredIncident(configIntact,cfg.armed)&&(outbox.incidentActive||outbox.micFaultActive)){outbox.endAlarm();outbox.micFaultActive=0;dirty=true;}
 restoredIncident=configIntact&&cfg.armed&&outbox.incidentActive;latestIncident.store(restoredIncident);restoredMicFault=cfg.armed&&outbox.micFaultActive;latestFault.store(restoredMicFault);
 if(dirty)saveOutbox();
}
String enc(const String& s){
 String out;const char* hx="0123456789ABCDEF";
 for(unsigned i=0;i<s.length();++i){unsigned char c=s[i];if(isalnum(c)||c=='-'||c=='_'||c=='.'||c=='~')out+=char(c);else{out+='%';out+=hx[c>>4];out+=hx[c&15];}}
 return out;
}
const char* noticeText(hm::Kind k){
 switch(k){
 case hm::PUSH_REMINDER:return "Heizomat-Stoerung weiterhin nicht zurueckgesetzt. Anlage vor Ort pruefen.";
 case hm::PUSH_ALARM:return "Wiederkehrender Heizomat-Alarmton erkannt. Anlage vor Ort pruefen.";
 case hm::PUSH_MIC_FAULT:return "Mikrofon/Audioerfassung gestoert. Ueberwachung nicht verlaesslich.";
 case hm::PUSH_MIC_RECOVERY:return "Audioerfassung wieder verfuegbar. Keine Aussage ueber Heizomat-Stoerung.";
 default:return "Testnachricht des Heizomat-Stoermelders.";
 }
}
// Network worker never writes NVS or modifies the outbox. Configuration is immutable
// for the lifetime of a boot; the main task owns all queue/persistence changes.
class BoundedReply : public Stream {
 public:
 char data[2049]{};size_t used=0;bool failed=false;
 int available() override{return 0;}
 int read() override{return -1;}
 int peek() override{return -1;}
 void flush() override{}
 size_t write(uint8_t byte) override{return write(&byte,1);}
 size_t write(const uint8_t* bytes,size_t count) override{
  if(failed||count>2048-used||memchr(bytes,0,count)){failed=true;setWriteError();return 0;}
  memcpy(data+used,bytes,count);used+=count;data[used]=0;return count;
 }
};
PushResult performPush(const hm::Notice& n){
 PushResult r;r.id=n.id;
 WiFiClientSecure tls;
 tls.setCACert(HM_ROOTS);tls.setHandshakeTimeout(5);
 HTTPClient http;http.setReuse(false);http.setConnectTimeout(5000);http.setTimeout(5000);http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
 const char* headers[]={"Retry-After"};http.collectHeaders(headers,1);
 if(!http.begin(tls,"https://api.pushover.net/1/messages.json")){r.code=-1001;return r;}
 String msg=String(noticeText(n.kind))+" [ID "+String(n.id)+"]";
 uint32_t now=epoch();
 if(n.bootDelayed||(n.epoch&&now>n.epoch&&now-n.epoch>30))msg+=" Nachgeholte Meldung.";
 if(!n.epoch)msg+=" Originalzeit unbekannt.";
 String body="token="+enc(cfg.token)+"&user="+enc(cfg.user)+"&title="+enc("HEIZOMAT")+"&message="+enc(msg);
 if(n.epoch)body+="&timestamp="+String(n.epoch);
 http.addHeader("Content-Type","application/x-www-form-urlencoded");
 r.code=http.POST(body);
 long retry=http.header("Retry-After").toInt();
 if(retry>0)r.retrySec=uint32_t(std::min<long>(retry,86400));
 if(r.code==200&&http.getSize()<=2048){
  // Use Arduino's chunked/identity HTTP decoder but bound the destination.
  // Main supervises the worker with a hard 60s deadline even if DNS/TLS hangs.
  BoundedReply reply;
  int written=http.writeToStream(&reply);
  r.accepted=!reply.failed&&written>0&&size_t(written)==reply.used&&hm::acceptedResponse(reply.data);
 }
 http.end();tls.stop();return r;
}
bool hmacHex(const char* key,const char* text,char out[65]){
 unsigned char digest[32];
 const mbedtls_md_info_t* info=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
 if(!info||mbedtls_md_hmac(info,(const unsigned char*)key,strlen(key),(const unsigned char*)text,strlen(text),digest)!=0)return false;
 constexpr char hex[]="0123456789abcdef";
 for(unsigned i=0;i<32;++i){out[i*2]=hex[digest[i]>>4];out[i*2+1]=hex[digest[i]&15];}out[64]=0;return true;
}
bool hmacSelfTest(){
 char result[65];
 return hmacHex("Jefe","what do ya want for nothing?",result)&&
 strcmp(result,"5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843")==0&&
 hmacHex("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","dGVzdA==",result)&&
 strcmp(result,"e7a65f89b04e3d4d4ec367168fd495aa0b003d4bfdc05ad11fac16ca2e565120")==0;
}
PushResult performSymcon(const hm::SymFrame& frame,const hm::SymConfig& config){
 PushResult r;r.sym=true;r.id=frame.seq;
 if(!hm::scValid(config)||!config.enabled){r.code=-1206;return r;}
 if(!hmacSelfTest()){r.code=-1207;return r;}
 char payload[512],encoded[700],signature[65],ackInput[69],ack[65];
 char fingerprint[65];
 if(!hmacHex(config.secret,"JVH-DIAG-KEY-V1",fingerprint)){r.code=-1207;return r;}
 memcpy(r.keyFingerprint,fingerprint,16);
 if(!hm::scPayload(frame,VERSION,payload,sizeof payload)){r.code=-1201;return r;}
 size_t encodedLen=0;
 if(mbedtls_base64_encode((unsigned char*)encoded,sizeof encoded,&encodedLen,(const unsigned char*)payload,strlen(payload))!=0||encodedLen>=sizeof encoded){r.code=-1202;return r;}
 encoded[encodedLen]=0;
 if(!hmacHex(config.secret,encoded,signature)){r.code=-1203;return r;}
 snprintf(ackInput,sizeof ackInput,"ack:%s",signature);
 // ackInput needs 4+64+1; verify HMAC of request signature is returned by receiver.
 if(!hmacHex(config.secret,ackInput,ack)){r.code=-1204;return r;}
 WiFiClientSecure tls;tls.setCACert(HM_SYMCON_ROOTS);tls.setHandshakeTimeout(10);
 HTTPClient http;http.setReuse(false);http.setConnectTimeout(5000);http.setTimeout(5000);
 http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
 const char* headers[]={"Retry-After"};http.collectHeaders(headers,1);
 if(!http.begin(tls,config.url)){r.code=-1205;return r;}
 // Send precisely the bytes signed above, without dynamic String assembly.
 char body[800];
 int bodyLen=snprintf(body,sizeof body,"{\"p\":\"%s\",\"sig\":\"%s\"}",encoded,signature);
 if(bodyLen<0||size_t(bodyLen)!=encodedLen+64+17||size_t(bodyLen)>=sizeof body){http.end();tls.stop();r.code=-1208;return r;}
 http.addHeader("Content-Type","application/json");
 r.code=http.POST(reinterpret_cast<uint8_t*>(body),size_t(bodyLen));
 if(r.code<0){char detail[160];r.tlsError=tls.lastError(detail,sizeof detail);}
 long retry=http.header("Retry-After").toInt();if(retry>0)r.retrySec=uint32_t(std::min<long>(retry,3600));
 // A temporary timing/sequence rejection can heal quickly after NTP or
 // the next snapshot. Respect an explicit Retry-After and 429 unchanged.
 if(r.code==403||r.code==409)r.retrySec=std::max<uint32_t>(30,r.retrySec);
 else if(r.code>=400&&r.code<500&&r.code!=429)r.retrySec=std::max<uint32_t>(120,r.retrySec);
 if(r.code==200&&http.getSize()<=2048){
  BoundedReply reply;int written=http.writeToStream(&reply);
  char expected[80];snprintf(expected,sizeof expected,"{\"ack\":\"%s\"}",ack);
  r.accepted=!reply.failed&&written>0&&size_t(written)==reply.used&&strcmp(expected,reply.data)==0;
 }
 http.end();tls.stop();return r;
}
void pushTask(void*){
 NetJob j;
 for(;;){
  if(xQueueReceive(pushJobs,&j,portMAX_DELAY)==pdTRUE){
   PushResult r=j.sym?performSymcon(j.frame,j.config):performPush(j.notice);
   xQueueSend(pushResults,&r,portMAX_DELAY);
  }
 }
}
hm::SymState symSnapshot(){
 hm::SymState s;AudioStatus a=snapshot();uint64_t t=ms();
 s.armed=cfg.armed;s.alarm=cfg.armed&&(a.active||outbox.incidentActive||latestIncident.load());
 s.candidate=cfg.armed&&!s.alarm&&(a.qualifyingMs>0||a.count>0);
 s.audio=a.healthy&&a.lastGood&&t>=a.lastGood&&t-a.lastGood<1000&&!latestFault.load()&&!outbox.micFaultActive;
 s.storage=configIntact&&nvsOK&&!storageFault&&!networkStorageFault&&queueWritable&&!dirty&&notices.load()&&audioHandle&&supervisorHandle&&hardwareWatchdogOK&&!ledFault();
 s.pushOK=!deliveryDegraded&&pushHandle&&hm::keyValid(cfg.user)&&hm::keyValid(cfg.token);
 s.journalOK=symJournalOK&&symConfigOK;s.alarms=symJournal.count;s.lastAlarm=symJournal.lastAlarm;s.accepted=outbox.series.accepted;return s;
}
// The NVS record is read-only here: an intermittent read failure is retried
// even while sending is blocked. A different key is never adopted silently.
void checkSymConfig(uint64_t t){
 if(symInFlight||otaStarted||restarting||t<nextSymConfigCheck||(!symCfg.enabled&&symConfigOK&&symGuard.matches(symCfg)))return;
 nextSymConfigCheck=t+30000;
 hm::SymConfig persisted{};
 bool wasOK=symConfigOK;
 if(!nvsOK||nvs.getBytesLength("scfg")!=sizeof persisted||nvs.getBytes("scfg",&persisted,sizeof persisted)!=sizeof persisted||!symGuard.verify(persisted,symCfg)){
  symConfigOK=false;++symConfigReadErrors;symStatus="Symcon-Konfiguration nicht verifiziert; erneute Pruefung geplant";return;
 }
 symConfigOK=true;
 if(!wasOK)symStatus="Symcon-Konfiguration wieder verifiziert; normales Lebenszeichen";
}
bool trySymcon(uint64_t t,bool overdueOnly=false){
 if(!symCfg.enabled||!symConfigOK||symInFlight||inFlight||restarting||otaStarted||!pushHandle||!epoch()||!wifiReady())return false;
 if(hm::scPauseActive(symPauseEpoch,epoch(),t)){symStatus="Symcon nach Netzwerkhaenger voruebergehend pausiert; Pushover aktiv";return false;}
 // Clear an expired persisted quarantine; it must not reactivate next reboot.
 if(symPauseEpoch){symPauseEpoch=0;if(nvsOK&&nvs.isKey("scpause"))nvs.remove("scpause");}
 hm::SymState state=symSnapshot();
 if(overdueOnly?!symSchedule.overdueSlot(t,state,true):!symSchedule.due(t,state,true))return false;
 // Acoustic qualification runs independently; don't suppress healthy
 // heartbeats for an indefinitely fluctuating near-threshold candidate.
 if(!symGuard.matches(symCfg)){symConfigOK=false;nextSymConfigCheck=0;symStatus="Symcon-RAM-Konfiguration wird neu geprueft";return false;}
 NetJob job;job.sym=true;job.config=symCfg;job.frame.state=state;job.frame.epoch=epoch();
 if(++symSeq==0)++symSeq;job.frame.seq=symSeq;bootId.toCharArray(job.frame.boot,sizeof job.frame.boot);
 if(xQueueSend(pushJobs,&job,0)!=pdTRUE)return false;
 symInFlight=true;symStarted=t;symSchedule.start(t,state);symStatus="HTTPS-Lebenszeichen laeuft";++symAttempts;return true;
}
void manageReminder(){
 if(!configIntact)return;
 uint64_t t=ms();
 if(outbox.pruneReminders(inFlight))dirty=true;
 if(dirty&&t>=nextStore)saveOutbox();
 if(!cfg.armed||!outbox.incidentActive){repeatDue=0;return;}
 if(restarting||outbox.series.pendingId)return;
 // Give a restored incident time to clear if the actual alarm has stopped.
 if(restoredIncident&&t<uint64_t(cfg.alarm.clear)+2000)return;
 if(!repeatDue){
  if(!epoch())return;
  repeatDue=t+uint64_t(outbox.series.remainingAfterBoot(epoch()))*1000;
 }
 if(t>=repeatDue){
  // One pending notification per incident, no catch-up storm after outage.
  unsigned limit=outbox.series.accepted?12:16;
  if(outbox.count<limit&&outbox.queueSeries(epoch())){dirty=true;saveOutbox();}
 }
}
void sendOne(){
 if(!configIntact)return;
 uint64_t t=ms();
 PushResult r;
 if(pushResults&&xQueueReceive(pushResults,&r,0)==pdTRUE){
  transportRecovery.result(t,r.code);
  if(r.sym){
   if(!symInFlight||r.id!=symSeq){symStatus="Interner Symcon-Queue-Konflikt";saveOutbox();ESP.restart();return;}
   symInFlight=false;symHttp=r.code;symTlsError=r.tlsError;symSchedule.finish(t,r.accepted,r.retrySec);
   if(r.accepted)++symAccepted;
   if(r.code==403)++symAuthErrors;
   if(r.code<=-1200)++symLocalErrors;
   if(r.code==200&&!r.accepted)++symAckErrors;
   if(r.keyFingerprint[0])memcpy(symKeyFingerprint,r.keyFingerprint,sizeof symKeyFingerprint);
   symStatus=r.accepted?"Symcon hat Zustand signiert bestaetigt":(r.code==403?"Symcon HTTP 403: Anfrage abgelehnt; Authentifizierung pruefen":"Symcon nicht bestaetigt; Wiederholung geplant");
  }else{
  if(inFlight!=r.id||!outbox.count||outbox.items[0].id!=r.id){
   pushStatus="Interner Queue-Konflikt; Neustart zur Sicherung";saveOutbox();ESP.restart();return;
  }
  inFlight=0;lastHttp=r.code;
  if(r.accepted){
   if(outbox.acceptSeries(r.id,epoch()))repeatDue=t+uint64_t(hm::intervalSeconds(outbox.series.accepted))*1000;
   lastAccepted=r.id;if(outbox.items[0].kind==hm::PUSH_TEST)lastTestAccepted=r.id;
   outbox.pop();dirty=true;saveOutbox();retryDelay=15000;nextSend=t+2000;deliveryDegraded=false;backoffServer=false;
   pushStatus="Pushover hat Nachricht angenommen; Handy separat pruefen";
  }else{
   deliveryDegraded=true;backoffServer=r.retrySec>0||(r.code>=400&&r.code<500);
   if(r.code>=400&&r.code<500&&r.code!=429){retryDelay=1800000;pushStatus="HTTP "+String(r.code)+": Konfiguration/Quota pruefen";}
   else{retryDelay=std::min<uint32_t>(retryDelay*2,900000);pushStatus="HTTPS/API-Fehler "+String(r.code)+"; Wiederholung geplant";}
   nextSend=t+std::max<uint64_t>(retryDelay,uint64_t(r.retrySec)*1000);
  }
  }
 }
 if(symInFlight){
  // Same hard bound as Pushover. Never create another concurrent TLS task.
  if(t-symStarted>60000){
   // A hung optional channel must not create a fast restart loop that prevents
   // the five-minute alarm qualification. Persist a 15-minute quarantine.
   symPauseEpoch=hm::netPauseDeadline(epoch());
   if(nvsOK)nvs.putUInt("scpause",symPauseEpoch);
   symStatus="Symcon-Netzwerk-Task haengt; Wiederanlauf mit Symcon-Pause";saveOutbox();ESP.restart();
  }
  return;
 }
 if(inFlight){
  if(t-pushStarted>60000){
   // A hung push worker must not restart every 60 s and prevent the
   // five-minute acoustic qualification. Pause only the failing channel.
   pushPauseEpoch=hm::netPauseDeadline(epoch());
   if(nvsOK)nvs.putUInt("ppause",pushPauseEpoch);
   pushStatus="Pushover-Netzwerk-Task haengt; Wiederanlauf mit Pushover-Pause";saveOutbox();ESP.restart();
  }
  return;
 }
 if(restarting||otaStarted)return;
 bool pushPaused=hm::scPauseActive(pushPauseEpoch,epoch(),t);
 if(pushPaused){deliveryDegraded=true;pushStatus="Pushover nach Netzwerkhaenger pausiert; Symcon bleibt verfuegbar";}
 if(!pushPaused&&pushPauseEpoch){pushPauseEpoch=0;if(nvsOK&&nvs.isKey("ppause"))nvs.remove("ppause");}
 if(!pushPaused&&outbox.count&&!(dirty&&!storageFault)&&t>=nextSend){
  if(outbox.promoteAlarm(inFlight)){dirty=true;saveOutbox();}
  if(!pushHandle){pushStatus="Versand-Task nicht verfuegbar";return;}
  if(!wifiReady()){pushStatus="WLAN fehlt; Nachrichten bleiben gespeichert";return;}
  if(!epoch()){pushStatus="Warte auf gueltige Uhrzeit (NTP)";return;}
  if(!hm::keyValid(cfg.user)||!hm::keyValid(cfg.token))pushStatus="Pushover-Schluessel fehlen";
  else{
   hm::Notice n=outbox.items[0];
   // The CURRENT first acoustic alarm still has priority. Historical
   // alarm notices must not starve live monitoring. Otherwise reserve an
   // occasional overdue heartbeat slot rather than draining an arbitrary
   // backlog first. Both channels still use a single bounded TLS worker.
   if(!outbox.isCurrentFirstAlarm(n)&&trySymcon(t,true))return;
   if(!(n.kind==hm::PUSH_REMINDER&&restoredIncident&&t<uint64_t(cfg.alarm.clear)+2000)){
    NetJob job;job.notice=n;
    if(xQueueSend(pushJobs,&job,0)==pdTRUE){inFlight=n.id;pushStarted=t;pushStatus="HTTPS-Versand laeuft";}
    return; // Pushover has priority whenever a send is due.
   }
  }
 }
 trySymcon(t);
}
String esc(const String& s){
 String out;for(unsigned i=0;i<s.length();++i)switch(s[i]){case '&':out+="&amp;";break;case '<':out+="&lt;";break;case '>':out+="&gt;";break;case '"':out+="&quot;";break;case '\'':out+="&#39;";break;default:out+=s[i];}
 return out;
}
bool auth(){
 if(web.authenticate("admin",cfg.admin))return true;
 web.requestAuthentication(DIGEST_AUTH,"Heizomat Monitor","Anmeldung erforderlich");return false;
}
bool mutation(){
 if(!auth())return false;
 if(web.arg("csrf")!=csrf){web.send(403,"text/plain","Gueltiges Formular erforderlich.");return false;}
 if(restarting){web.send(409,"text/plain","Neustart laeuft bereits.");return false;}
 return true;
}
hm::PanelView currentPanel(){
 AudioStatus a=snapshot();
 uint64_t t=ms();
 hm::PanelInput p;
 p.armed=cfg.armed||(!configIntact&&outbox.incidentActive);
 p.alarm=(cfg.armed||!configIntact)&&(a.active||outbox.incidentActive||latestIncident.load());
 p.configFault=!configIntact;
 p.qualifying=a.qualifyingMs>0||a.count>0;
 p.audioLive=a.healthy&&a.lastGood&&t>=a.lastGood&&t-a.lastGood<1000&&!latestFault.load()&&!outbox.micFaultActive;
 p.servicesReady=configIntact&&hardwareWatchdogOK&&!storageFault&&!networkStorageFault&&!deliveryDegraded&&ledHandle&&ledDriverOK.load()&&!ledFault()&&symConfigOK&&(!symCfg.enabled||(symJournalOK&&!symSchedule.stale(t)))&&audioHandle&&pushHandle&&supervisorHandle&&notices.load()&&
   wifiReady()&&epoch()!=0&&hm::keyValid(cfg.user)&&hm::keyValid(cfg.token);
 p.restarting=restarting||otaStarted;
 return hm::panelView(p);
}
void statusRoute(){
 if(!auth())return;
 hm::PanelView v=currentPanel();
 // Values are fixed, trusted strings without JSON control characters.
 String body="{\"color\":\""+String(v.color)+"\",\"title\":\""+String(v.title)+"\",\"detail\":\""+String(v.detail)+"\"}";
 web.sendHeader("Cache-Control","no-store, max-age=0");
 web.send(200,"application/json; charset=utf-8",body);
}
String statusPanel(){
 hm::PanelView v=currentPanel();
 String h="<section id='heaterStatus' role='status' aria-live='polite' class='heater-status "+String(v.color)+"'><div class='heater-label'>AKTUELLER HEIZOMAT-STATUS</div><div id='heaterTitle' class='heater-title'>"+esc(v.title)+"</div><div id='heaterDetail' class='heater-detail'>"+esc(v.detail)+"</div><div id='heaterTime' class='heater-time'>Momentaufnahme beim Seitenaufruf.</div></section>";
 h+=R"HEIZHTML(<script>
 (function(){
  "use strict";
  var panel=document.getElementById("heaterStatus"), title=document.getElementById("heaterTitle"),
      detail=document.getElementById("heaterDetail"), stamp=document.getElementById("heaterTime");
  var busy=false,lastOK=0;
  function show(color,t,d,note){
   panel.className="heater-status "+color;
   title.textContent=t;detail.textContent=d;stamp.textContent=note;
  }
  function unavailable(){
   lastOK=0;
   show("amber","STATUS NICHT VERFÜGBAR","Keine aktuellen Daten vom Heizomat Monitor. Verbindung prüfen.","Warte auf aktuelle Daten …");
  }
  async function poll(){
   if(busy||document.hidden)return;
   busy=true;
   var ctrl=new AbortController(), timeout=setTimeout(function(){ctrl.abort();},3000);
   try {
    var r=await fetch("/status",{cache:"no-store",credentials:"same-origin",signal:ctrl.signal,redirect:"error"});
    if(!r.ok)throw new Error("Status "+r.status);
    var v=await r.json();
    if(["green","red","amber"].indexOf(v.color)<0||typeof v.title!=="string"||typeof v.detail!=="string")throw new Error("Status");
    if(document.hidden||navigator.onLine===false){unavailable();return;}
    lastOK=Date.now();
    show(v.color,v.title,v.detail,"Aktualisiert: "+new Date(lastOK).toLocaleTimeString("de-DE")+" · Live");
   }catch(e){unavailable();}
   finally{clearTimeout(timeout);busy=false;}
  }
  window.addEventListener("offline",unavailable);
  window.addEventListener("online",poll);
  document.addEventListener("visibilitychange",function(){unavailable();if(!document.hidden)poll();});
  setInterval(function(){if(lastOK&&Date.now()-lastOK>5000)unavailable();},500);
  setInterval(poll,2000);
  unavailable();poll();
 })();
 </script>)HEIZHTML";
 return h;
}
String boolText(bool b){return b?"JA":"NEIN";}
String summaryText(const CalSummary& c){
 if(!c.frames)return "Noch keine Messung";
 return "Frames "+String(c.frames)+" / Tonframes "+String(c.tonal)+" / Fehler "+String(c.errors)+
 "\nHaeufigster Peak "+String(c.hz)+" Hz ("+String(c.votes)+" Frames)"+
 "\nRMS Mittel/Maximum "+String(c.meanRms,1)+" / "+String(c.maxRms,1)+
 "\nTonsegmente "+String(c.pulses)+"; Zielimpulse "+String(c.targetPulses)+"; Laenge "+String(c.minTone)+"-"+String(c.maxTone)+" ms"+
 "\nPeriodendauer (Ende-Ende) "+String(c.minPeriod)+"-"+String(c.maxPeriod)+" ms";
}
hm::LedState statusLedState(){
 AudioStatus a=snapshot();uint64_t t=ms();
 bool alarm=a.active||outbox.incidentActive||latestIncident.load();
 bool audioLive=a.healthy&&a.lastGood&&t>=a.lastGood&&t-a.lastGood<1000&&!latestFault.load()&&!outbox.micFaultActive;
 bool online=wifiReady()&&epoch()!=0&&(!symCfg.enabled||(symConfigOK&&!symSchedule.stale(t)));
 bool starting=t<3000||restarting||otaStarted;
 bool technical=!configIntact||!hardwareWatchdogOK||networkStorageFault||storageFault||ledFault()||
   (cfg.armed&&(!audioLive||deliveryDegraded||!audioHandle||!pushHandle||!supervisorHandle||!notices.load()||!symConfigOK||(symCfg.enabled&&!symJournalOK)));
 return hm::ledState(starting,cfg.armed||(!configIntact&&outbox.incidentActive),alarm,online,technical,a.qualifyingMs>0||a.count>0);
}
void publishLed(){ledDesired.store(uint8_t(statusLedState()));}
void statusLedTask(void*){
 bool initialized=false;uint64_t nextInit=0;
 hm::LedColor previous{255,255,255};
 rmt_data_t symbols[25]{};
 for(;;){
  uint64_t t=ms();ledBeatSec.store(uint32_t(t/1000));
  uint32_t mainBeat=mainBeatSec.load(),nowSec=uint32_t(t/1000);bool stale=nowSec>=mainBeat&&nowSec-mainBeat>5;
  hm::LedState state=hm::supervisedLed(hm::LedState(ledDesired.load()),stale,latestIncident.load());
  hm::LedColor c=hm::ledColor(state,t);
  if(!initialized&&t>=nextInit){
   nextInit=t+5000;
   initialized=rmtInit(LED_PIN,RMT_TX_MODE,RMT_MEM_NUM_BLOCKS_1,10000000);
   if(initialized)rmtSetEOT(LED_PIN,0);
  }
  if(initialized&&!(c==previous)){
   if(rmtTransmitCompleted(LED_PIN)){
    uint8_t bytes[3]={c.g,c.r,c.b};unsigned i=0;
    for(uint8_t x:bytes)for(int bit=7;bit>=0;--bit){
     bool h=x&(1u<<bit);symbols[i].level0=1;symbols[i].duration0=h?8:4;symbols[i].level1=0;symbols[i].duration1=h?4:8;++i;
    }
    symbols[24].level0=0;symbols[24].duration0=800;symbols[24].level1=0;symbols[24].duration1=1;
    bool ok=rmtWrite(LED_PIN,symbols,25,20);
    ledDriverOK.store(ok);if(ok)previous=c;
   }else ledDriverOK.store(false);
  }else if(!initialized)ledDriverOK.store(false);
  vTaskDelay(pdMS_TO_TICKS(80));
 }
}
String report(){
 AudioStatus a=snapshot();uint64_t t=ms();
 bool live=a.healthy&&a.lastGood&&t-a.lastGood<1000;
 String s="=== HEIZOMAT MONITOR "+String(VERSION)+" ===\nExtra-Stoerungsinformation, keine Heizungssteuerung\n";
 s+="Laufzeit s: "+String(uint32_t(t/1000))+"\nKonfiguriert/scharf: "+boolText(cfg.armed)+"\n";
 s+="Geraetekonfiguration intakt: "+boolText(configIntact)+"\n";
 auto daily=hm::berlinTime(dailyStorageOK?lastDailyAttemptEpoch:0);
 char dailyText[32];if(daily.day)snprintf(dailyText,sizeof dailyText,"%08lu %02u:%02u:%02u",(unsigned long)daily.day,unsigned(daily.hour),unsigned(daily.minute),unsigned(daily.second));else strcpy(dailyText,"-");
 s+="Tagesneustart: 05:30 MEZ/MESZ / letzter Versuch lokal: "+String(dailyText)+" / jetziger Boot geplant: "+boolText(plannedBoot)+" / Speicher intakt: "+boolText(dailyStorageOK)+" / NTP frisch: "+boolText(freshDailyClock(t))+" / "+String(dailyStatus)+"\n";
 s+="Audio intakt: "+boolText(live)+"\nErkennung: "+String(a.active?(cfg.armed?"ALARM":"TESTALARM"):"kein bestaetigtes Alarmmuster")+"\n";
 s+="PDM CLK/DAT: 39/38; Frames: "+String(a.frames)+" Fehler: "+String(a.errors)+" Clipping: "+String(a.clipFrames)+"\n";
 s+="RMS: "+String(a.rms,1)+" Zielpeak: "+String(a.peakHz,0)+" Hz Tonanteil: "+String(a.fraction,2)+" Breitbandpeak (nur unscharf): "+String(a.wideHz,0)+" Hz\n";
 s+="Pulse: "+String(a.pulses)+" Fenster: "+String(a.count)+" Laenge: "+String(a.lengthMs)+" ms Periodendauer: "+String(a.periodMs)+" ms\n";
 s+="Zeitqualifikation: "+String(uint32_t(a.qualifyingMs/1000))+" s / gespeicherter Alarm: "+boolText(outbox.incidentActive)+"\n";
 s+="Frequenz: "+String(cfg.tone.frequency,0)+" +/- "+String(cfg.tone.tolerance,0)+" Hz / halbe Frequenz "+boolText(cfg.tone.useHalfFrequency)+" / min RMS "+String(cfg.tone.minRms,0)+" / Tonanteil "+String(cfg.tone.minFraction,2)+"\n";
 s+="Tonlaenge "+String(cfg.tone.minFrames*20)+"-"+String(cfg.tone.maxFrames*20)+" ms; min Periodendauer "+String(cfg.alarm.minInterval)+" ms; max Abstand "+String(cfg.alarm.maxGap)+" ms; Reset "+String(cfg.alarm.clear)+" ms\n";
 s+="Zeitregel "+boolText(cfg.alarm.useTime)+" "+String(cfg.alarm.duration/1000)+" s / Zaehlerregel "+boolText(cfg.alarm.useCount)+" "+String(cfg.alarm.count)+" in "+String(cfg.alarm.window/1000)+" s\n";
 s+="WLAN: "+String(wifiReady()?"verbunden":"getrennt")+" RSSI "+String(wifiReady()?WiFi.RSSI():0)+" dBm\n";
 if(radioStarted){RiskGuard guard(hm::RiskPhase::Radio);s+="LAN-IP: "+WiFi.localIP().toString()+" / MAC: "+WiFi.macAddress()+" / Gateway: "+WiFi.gatewayIP().toString()+" / Maske: "+WiFi.subnetMask().toString()+" / DNS: "+WiFi.dnsIP(0).toString()+", "+WiFi.dnsIP(1).toString()+"\n";}
 else s+="LAN-IP: Funk noch nicht initialisiert\n";
 s+="IP-Modus: "+String(disableFixedPending?"DHCP beim naechsten Funk-/Geraeteneustart":(fixedApplied?"Statisch aktiv":(fixedWanted()?"Statisch gespeichert; ab naechstem Funk-/Geraeteneustart":"DHCP")))+" / feste IP: "+(fixedWanted()?addressOf(fixedNetwork.ip).toString():String("-"))+" / Netzwerkspeicherfehler: "+boolText(networkStorageFault)+"\n";
 s+="WLAN-Verbindungsversuche: "+String(wifiAttempts)+" / Abbrueche: "+String(wifiDisconnects)+" / Funk-Neustarts: "+String(wifiRadioResets)+" / Reset-Grund: "+String(int(esp_reset_reason()))+"\n";
 s+="LED: "+String(hm::ledName(statusLedState()))+" / Treiber intakt: "+boolText(!ledFault()&&ledDriverOK.load())+"\n";
 s+="WLAN-Startschutz Rest s: "+String(uint32_t(radioHoldUntil>t?(radioHoldUntil-t)/1000:0))+" / Web-Startschutz Rest s: "+String(uint32_t(webHoldUntil>t?(webHoldUntil-t)/1000:0))+" / Funkmodusfehler: "+String(radioModeFailures)+"\n";
 s+="Hardware-Task-Watchdog: "+boolText(hardwareWatchdogOK)+" / Transportfehler: "+String(transportRecovery.errors())+" / zusaetzliche Funkreparaturen: "+String(transportRepairs)+"\n";
 s+="Push-Folge: 5 / 5 / 5 min, danach bis Push 10 alle 30 min, anschliessend alle 60 min ohne Limit\n";
 s+="Pushs im aktuellen Alarm (API angenommen): "+String(outbox.series.accepted)+"; ";
 if(!outbox.incidentActive)s+="keine aktive Folge\n";
 else if(outbox.series.pendingId)s+="naechster Push in Warteschlange\n";
 else s+="naechster Abstand "+String(hm::intervalSeconds(outbox.series.accepted)/60)+" min / Restzeit s: "+String(repeatDue>t?uint32_t((repeatDue-t+999)/1000):0)+"\n";
 s+="NTP gueltig: "+boolText(epoch()!=0)+" / Push konfiguriert: "+boolText(hm::keyValid(cfg.user)&&hm::keyValid(cfg.token))+"\n";
 s+="Versand beeintraechtigt: "+boolText(deliveryDegraded)+"\n";
 s+="Symcon aktiviert: "+boolText(symCfg.enabled)+" / Konfiguration intakt: "+boolText(symConfigOK)+" / Journal intakt: "+boolText(symJournalOK)+"\n";
 if(symCfg.enabled){uint64_t age=symSchedule.age(t);s+="Symcon: "+symStatus+" / HTTP "+String(symHttp)+" / TLS Fehlercode "+String(symTlsError)+" / letzte Bestaetigung s: "+(age==UINT64_MAX?String("nie"):String(uint32_t(age/1000)))+" / Alarmzaehler "+String(symJournal.count)+"\n";s+="Symcon Versuche/Bestaetigungen: "+String(symAttempts)+"/"+String(symAccepted)+" / naechster Versuch in "+String(uint32_t(symSchedule.waitMs(t)/1000))+" s / Quarantaene: "+boolText(hm::scPauseActive(symPauseEpoch,epoch(),t))+"\n";}

 s+="Symcon Diagnose: HTTP403 "+String(symAuthErrors)+" / lokale Fehler "+String(symLocalErrors)+" / Antwortsignaturfehler "+String(symAckErrors)+" / Konfigurations-Lesefehler "+String(symConfigReadErrors)+" / Schluessel-Fingerprint "+String(symKeyFingerprint[0]?symKeyFingerprint:"-")+"\n";
 s+="Push: "+pushStatus+" / HTTP "+String(lastHttp)+" / zuletzt angenommen ID "+String(lastAccepted)+" / Warteschlange "+String(outbox.count)+" / verlorene Ereignisse "+String(outbox.lost)+"\n";
 s+="Gespeicherte Mikrofonstoerung: "+boolText(outbox.micFaultActive)+"\n";
 s+="Versand-Task bereit: "+boolText(pushHandle!=nullptr)+" / Laufende ID "+String(inFlight)+" / letzter Test angenommen ID "+String(lastTestAccepted)+"\n";
 s+="Nicht dauerhaft gespeicherte Warteschlange: "+boolText(dirty)+" / Queue beschreibbar: "+boolText(queueWritable)+"\n";
 s+="Audio-Task gestartet: "+boolText(audioHandle!=nullptr)+" / Speicherfehler (seit Boot): "+boolText(storageFault)+" / freier Heap "+String(ESP.getFreeHeap())+" / minimaler Heap "+String(ESP.getMinFreeHeap())+"\n";
 s+="Kalibrierung laeuft: "+String(a.calibrating)+"\nRUHE / BETRIEB:\n"+summaryText(a.quiet)+"\nALARMTEST:\n"+summaryText(a.alarm)+"\n";
 return s;
}
String numberField(const char* label,const char* name,const String& v){return "<label>"+String(label)+"<input required type='number' step='any' name='"+name+"' value='"+esc(v)+"'></label>";}
String secretField(const char* label,const char* name,const char* hint){return "<label>"+String(label)+"<input autocomplete='off' type='password' name='"+name+"' placeholder='"+hint+"'></label>";}
String checkField(const char* name,const char* label,bool checked){return "<label class='check'><input type='checkbox' name='"+String(name)+"' value='1' "+(checked?"checked":"")+"> "+label+"</label>";}
String hidden(){return "<input type='hidden' name='csrf' value='"+csrf+"'>";}
void home(){
 if(!auth())return;
 String h="<!doctype html><html lang='de'><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title>Heizomat Monitor</title><style>body{font:16px system-ui;max-width:780px;padding:20px;margin:auto;background:#f4f6f7;color:#17212b}section{background:white;border:1px solid #ddd;border-radius:12px;padding:16px;margin:12px 0}pre{white-space:pre-wrap;overflow-wrap:anywhere;font-size:13px}label{display:flex;flex-direction:column;gap:4px;padding:6px}label.check{display:block}input,button{padding:9px;border:1px solid #aaa;border-radius:7px;font:inherit}button{background:#166a55;color:white;cursor:pointer}a{color:#145c94}.warn{color:#98461b}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(210px,1fr));gap:5px}.heater-status{box-sizing:border-box;border:2px solid currentColor;padding:20px;margin:12px 0 18px;border-radius:12px}.heater-status.green{background:#e8f5ec;color:#155d32;border-color:#33965a}.heater-status.red{background:#fde9e8;color:#9c1b19;border-color:#d23e37}.heater-status.amber{background:#fff4dc;color:#80520a;border-color:#d4a044}.heater-label{font-size:12px;font-weight:700;letter-spacing:.07em;margin-bottom:8px}.heater-title{font-size:clamp(23px,5vw,36px);font-weight:800;line-height:1.15;overflow-wrap:anywhere}.heater-detail{font-size:15px;margin-top:8px}.heater-time{font-size:12px;margin-top:12px;opacity:.85}</style><h1>HEIZOMAT MONITOR</h1><p>Firmware "+String(VERSION)+"</p>"+statusPanel()+"<section><a href='/report'>Diagnosebericht (Text)</a> &nbsp; <a href='/'>Aktualisieren</a><pre>"+esc(report())+"</pre></section>";
 {
  h+="<section><h2>Kalibrierung</h2><p>Nur unscharf: je 45 s Ruhe/Betriebsgeraeusche und Originalton messen. Nach Ablauf aktualisieren. Messdaten nur lokal; kein Audio-Upload. Peak und Segmentstatistik sind Vorschlaege, nicht automatisch validiert.</p><form method='post' action='/cal'>"+hidden()+"<button name='mode' value='1'>Ruhe messen</button> <button name='mode' value='2'>Originalton messen</button></form></section>";
  h+="<section><h2>Einstellungen</h2><p class='warn'>Startwerte aus dem Originalvideo; Mikrofonpegel und Erkennung vor Ort pruefen. Keine Scharfschaltung ohne Mikrofontest, reale Kalibrierung und Push-Test. Speichern startet das Geraet neu; bei aktivem Alarm nur explizites Unscharfschalten erlaubt.</p><form method='post' action='/save'>"+hidden();
  h+="<label>WLAN-SSID<input name='ssid' maxlength='32' value='"+esc(cfg.ssid)+"'></label>";
  h+=secretField("WLAN-Passwort (leer = beibehalten)","wifi","nicht angezeigt");
  h+=secretField("Pushover User Key (30 Zeichen, leer = beibehalten)","user",hm::keyValid(cfg.user)?"gesetzt":"nicht gesetzt");
  h+=secretField("Pushover API Token (30 Zeichen, leer = beibehalten)","token",hm::keyValid(cfg.token)?"gesetzt":"nicht gesetzt");
  h+="<div class='grid'>";
  h+=numberField("Tonfrequenz Hz","freq",String(cfg.tone.frequency,0));
  h+=numberField("Toleranz Hz","tol",String(cfg.tone.tolerance,0));
  h+=checkField("half","Alternativ Grundton mit halber Frequenz und halber Toleranz erkennen",cfg.tone.useHalfFrequency);
  h+=numberField("Mindest-RMS","rms",String(cfg.tone.minRms,0));
  h+=numberField("Mindest-Tonanteil 0.1–0.95","fraction",String(cfg.tone.minFraction,2));
  h+=numberField("Min. Tondauer ms (20er Schritte)","mintone",String(cfg.tone.minFrames*20));
  h+=numberField("Max. Tondauer ms (20er Schritte)","maxtone",String(cfg.tone.maxFrames*20));
  h+=numberField("Min. Tonpause ms (20er Schritte)","off",String(cfg.tone.offFrames*20));
  h+=numberField("Min. Periodendauer ms (0=aus)","mininterval",String(cfg.alarm.minInterval));
  h+=numberField("Max. Abstand gueltiger Impulse s","maxgap",String(cfg.alarm.maxGap/1000));
  h+=numberField("Ruecksetzung ohne gueltigen Impuls s","clear",String(cfg.alarm.clear/1000));
  h+=numberField("Alarmzeit s","duration",String(cfg.alarm.duration/1000));
  h+=numberField("Impulszahl","count",String(cfg.alarm.count));
  h+=numberField("Zaehlfenster s","window",String(cfg.alarm.window/1000));
  h+="</div>"+checkField("usetime","Zeitregel aktiv",cfg.alarm.useTime)+checkField("usecount","Zaehlregel aktiv (ODER bei beiden)",cfg.alarm.useCount);
  h+=checkField("pinok","Mikrofon und Originalton vor Ort geprueft (bei jeder Scharfschaltung bestaetigen)",false)+checkField("armed","Scharf schalten (erst nach vollstaendigem Test)",cfg.armed);
  h+="<button>Speichern und neu starten</button></form></section>";
  h+="<section><h2>Feste LAN-IP</h2><p>Aktuell: "+WiFi.localIP().toString()+"; "+String(fixedApplied?"statisch":(fixedWanted()?"statisch gespeichert":"DHCP"))+". Vor dem Festlegen dieselbe IP im Router fuer diese MAC reservieren. Gateway, Netzmaske und DNS werden unveraendert uebernommen. Wirksam beim naechsten Kaltstart oder Funk-Neustart. Alle anderen Einstellungen bleiben intakt.</p>";
  if(wifiReady()&&!fixedApplied&&!fixedWanted())h+="<form method='post' action='/network'>"+hidden()+"<label class='check'><input type='checkbox' required name='reserved' value='1'> Aktuelle IP fest fuer dieses Geraet reserviert</label><input type='hidden' name='ip' value='"+WiFi.localIP().toString()+"'><button name='mode' value='fixed'>Aktuelle LAN-IP dauerhaft festlegen</button></form>";
  if(fixedWanted()||networkStorageFault||fixedApplied)h+="<form method='post' action='/network'>"+hidden()+"<button name='mode' value='dhcp'>DHCP ab naechstem Neustart wieder aktivieren</button></form>";
  h+="</section>";
  h+="<section><h2>Pushover</h2><form method='post' action='/test'>"+hidden()+"<button>Test-Push in Warteschlange legen</button></form></section>";
  h+="<section><h2>IP-Symcon Connect</h2><p>Optionaler, eigenstaendiger HTTPS-Kanal. Lebenszeichen alle 60 s und bei Zustandswechsel; keine Portfreigabe. Pushover bleibt unabhaengig.</p><form method='post' action='/symcon'>"+hidden();
  h+=checkField("enabled","Symcon aktivieren",symCfg.enabled);
  h+="<label>Kopplungscode aus JVHeizomat (optional, aktiviert automatisch)<input autocomplete='off' type='password' name='pairing' maxlength='270' placeholder='JVH1|...'></label>";
  h+="<label>Connect-WebHook-URL<input name='url' maxlength='191' value='"+esc(symCfg.url)+"' placeholder='https://...ipmagic.de/hook/jvheizomat'></label>";
  h+=secretField("Symcon-Schluessel (64 Hex-Zeichen, leer = beibehalten)","secret",symCfg.secret[0]?"gesetzt":"nicht gesetzt");
  h+="<button>Symcon speichern und verbinden</button></form><p id='symLive' role='status'>Warte auf Verbindungsstatus ...</p></section>";
  h+=R"HEIZSC(<script>(function(){
  var el=document.getElementById("symLive"),busy=false;
  async function poll(){if(busy||document.hidden)return;busy=true;var ctrl=new AbortController(),timer=setTimeout(function(){ctrl.abort();},3500);
    try{var r=await fetch("/symcon-status",{cache:"no-store",credentials:"same-origin",signal:ctrl.signal,redirect:"error"});if(!r.ok)throw Error();var v=await r.json();el.textContent=v.text;}
    catch(e){el.textContent="Symcon-Status derzeit nicht abrufbar."; }finally{clearTimeout(timer);busy=false;}
  }poll();setInterval(poll,3000);
 })();</script>)HEIZSC";
  h+="<section><h2>Push-Alarmfolge</h2><p>Erste Meldung nach der eingestellten Alarmzeit (Standard 5 min). Push 2 und 3 jeweils 5 min später. Push 4 bis 10 jeweils 30 min später, ab Push 11 stündlich, ohne Limit bis zur Alarmrücksetzung. Abstände ab API-Annahme.</p></section>";
  h+="<section><h2>Firmwareupdate (OTA)</h2><p>Nur passende Heizomat-App-BIN im vertrauenswuerdigen LAN. Nicht waehrend Alarm, Verdacht oder bei gestoerter Ueberwachung. Strom/WLAN bis zur Rueckmeldung nicht trennen.</p><form id='otaForm' method='post' enctype='multipart/form-data' action='/ota?csrf="+csrf+"'><input id='otaFile' type='file' name='firmware' accept='.bin' required><button id='otaButton'>Firmware installieren</button></form><p id='otaResult' role='status' aria-live='polite'></p>";
  h+=R"HEIZOTA(<script>
 (function(){
  "use strict";
  var form=document.getElementById("otaForm"),file=document.getElementById("otaFile"),button=document.getElementById("otaButton"),result=document.getElementById("otaResult");
  var sleep=function(ms){return new Promise(function(resolve){setTimeout(resolve,ms);});};
  async function health(){
   var ctrl=new AbortController(),timer=setTimeout(function(){ctrl.abort();},3500);
   try{var r=await fetch("/update-health",{cache:"no-store",credentials:"same-origin",signal:ctrl.signal,redirect:"error"});if(!r.ok)throw Error("Status "+r.status);return await r.json();}
   finally{clearTimeout(timer);}
  }
  form.addEventListener("submit",async function(e){
   e.preventDefault();if(button.disabled)return;
   var f=file.files[0];if(!f||f.size<1024||f.size>3342336){result.textContent="Ungültige App-Größe.";return;}
   button.disabled=true;var uploaded=false,uncertain=false,before;
   try{
    before=await health();
    if(!before.allowed){result.textContent="Update zurzeit nicht freigegeben. Keine Firmware geschrieben.";return;}
    result.textContent="Firmware wird übertragen und geprüft. Nicht ausschalten.";
    var data=new FormData(form),ctrl=new AbortController(),timer=setTimeout(function(){ctrl.abort();},180000);
    try{
     var r=await fetch(form.action+"&size="+f.size,{method:"POST",body:data,credentials:"same-origin",signal:ctrl.signal,redirect:"error"});
     if(!r.ok){result.textContent="Update abgelehnt (HTTP "+r.status+"). Keine automatische Wiederholung.";return;}
     uploaded=true;
    }catch(err){uncertain=true;}finally{clearTimeout(timer);}
    if(uploaded||uncertain){
     result.textContent="Warte auf Neustart und automatische Funktionsprüfung …";
     var deadline=Date.now()+120000,good=0,last=null,wanted=f.name.match(/^HEIZOMAT_v([0-9]+\.[0-9]+\.[0-9]+(?:-RC[0-9]+)?)_OTA\.bin$/i);
     while(Date.now()<deadline){
      await sleep(2000);
      try{
       last=await health();
       if(last.boot!==before.boot&&last.slot!==before.slot&&last.ready&&last.armed===before.armed&&(!wanted||last.version===wanted[1]))good++;else good=0;
       if(good>=2){result.textContent="Firmware "+last.version+" gestartet und Überwachung betriebsbereit. Seite kann aktualisiert werden.";return;}
      }catch(err){good=0;}
     }
     result.textContent="Update-Ergebnis nicht eindeutig bestätigt. Nicht erneut installieren, bevor der Zustand geklärt ist.";
    }
   }catch(err){result.textContent="Keine sichere Verbindung zum Gerät. Update nicht gestartet.";}
   finally{button.disabled=false;}
  });
 })();
 </script>)HEIZOTA";
  h+="</section>";
  h+="<section><h2>Einrichtung</h2><form method='post' action='/setup-ap'>"+hidden()+"<button>Einrichtungs-WLAN aktivieren (15 Minuten)</button></form></section>";
 }
 h+="<p>Nur zusaetzliche Information: kein Alarmton bedeutet nicht, dass die Heizung stoerungsfrei ist.</p></html>";
 web.sendHeader("Cache-Control","no-store");web.send(200,"text/html; charset=utf-8",h);
}
bool num(const char* name,double low,double high,double& x){
 if(!web.hasArg(name))return false;String a=web.arg(name);if(a.length()<1||a.length()>20)return false;
 char* e=nullptr;x=strtod(a.c_str(),&e);return e&&*e==0&&std::isfinite(x)&&x>=low&&x<=high;
}
bool fieldU(const char* name,uint32_t low,uint32_t high,uint32_t& x){
 double v;if(!num(name,low,high,v)||floor(v)!=v)return false;x=uint32_t(v);return true;
}
template<size_t N> bool copyField(const char* name,char (&dest)[N],bool keepEmpty){
 if(!web.hasArg(name))return false;String s=web.arg(name);
 if(keepEmpty&&s.isEmpty())return true;
 if(s.length()>=N)return false;
 for(unsigned i=0;i<s.length();++i)if(s[i]==0)return false;
 memset(dest,0,N);s.toCharArray(dest,N);return true;
}
void badConfig(){web.send(400,"text/plain","Ungueltige/fehlende Einstellungen. Nichts gespeichert.");}
void symconStatusRoute(){
 if(!auth())return;String text;
 if(!symConfigOK)text="Symcon-Konfiguration fehlerhaft.";
 else if(!symCfg.enabled)text="Symcon deaktiviert.";
 else{
  text=symStatus+" / HTTP "+String(symHttp)+" / TLS Fehlercode "+String(symTlsError);
  uint64_t age=symSchedule.age(ms());
  if(age!=UINT64_MAX)text+=" / letzte signierte Bestaetigung vor "+String(uint32_t(age/1000))+" s";
 }
 // symStatus contains only fixed literals; no credentials or user input.
 web.sendHeader("Cache-Control","no-store");web.send(200,"application/json","{\"text\":\""+text+"\"}");
}
void symconSave(){
 if(!mutation())return;
 if(symInFlight||otaStarted){web.send(409,"text/plain","Symcon-Versand oder Update laeuft. Bitte kurz warten.");return;}
 hm::SymConfig c=symCfg;c.enabled=web.hasArg("enabled");
 String pairing=web.arg("pairing");pairing.trim();
 if(!pairing.isEmpty()){
  if(pairing.length()>270||!hm::scPairing(pairing.c_str(),c)){badConfig();return;}
 }else if(!copyField("url",c.url,true)||!copyField("secret",c.secret,true)||!hm::scValid(c)){badConfig();return;}
 if(!saveSymConfig(c)){symConfigOK=false;web.send(500,"text/plain","Symcon-Konfiguration nicht sicher gespeichert. Pushover unveraendert.");return;}
 // No reboot, no scharfschaltung changes, immutable config during worker use.
 symCfg=c;symGuard.remember(c);symConfigOK=true;nextSymConfigCheck=0;symKeyFingerprint[0]=0;symPauseEpoch=0;if(nvsOK&&nvs.isKey("scpause"))nvs.remove("scpause");symSchedule=hm::SymSchedule{};symAttempts=0;symAccepted=0;symHttp=0;symTlsError=0;symStatus=c.enabled?"Warte auf HTTPS-Bestaetigung":"Deaktiviert";
 web.sendHeader("Location","/");web.send(303,"text/plain","Symcon gespeichert. Kein Neustart.");
}
void saveRoute(){
 if(!mutation())return;if(otaStarted){web.send(409,"text/plain","Firmwareupdate laeuft.");return;}hm::DeviceConfig c=cfg;double x;uint32_t v;
 if(!copyField("ssid",c.ssid,false)||!copyField("wifi",c.wifi,true)||!copyField("user",c.user,true)||!copyField("token",c.token,true)){badConfig();return;}
 if((c.user[0]&&!hm::keyValid(c.user))||(c.token[0]&&!hm::keyValid(c.token))){badConfig();return;}
 if(!num("freq",200,7500,x)){badConfig();return;}c.tone.frequency=x;
 if(!num("tol",50,1000,x)){badConfig();return;}c.tone.tolerance=x; c.tone.useHalfFrequency=web.hasArg("half");
 if(!num("rms",1,30000,x)){badConfig();return;}c.tone.minRms=x;
 if(!num("fraction",.1,.95,x)){badConfig();return;}c.tone.minFraction=x;
 if(!fieldU("mintone",20,10000,v)||v%20){badConfig();return;}c.tone.minFrames=v/20;
 if(!fieldU("maxtone",20,10000,v)||v%20){badConfig();return;}c.tone.maxFrames=v/20;
 if(!fieldU("off",20,1000,v)||v%20){badConfig();return;}c.tone.offFrames=v/20;
 if(!fieldU("mininterval",0,180000,c.alarm.minInterval)){badConfig();return;}
 if(!fieldU("maxgap",1,180,v)){badConfig();return;}c.alarm.maxGap=v*1000;
 if(!fieldU("clear",2,3600,v)){badConfig();return;}c.alarm.clear=v*1000;
 if(!fieldU("duration",1,3600,v)){badConfig();return;}c.alarm.duration=v*1000;
 if(!fieldU("count",1,256,v)){badConfig();return;}c.alarm.count=v;
 if(!fieldU("window",1,3600,v)){badConfig();return;}c.alarm.window=v*1000;
 c.alarm.useTime=web.hasArg("usetime");c.alarm.useCount=web.hasArg("usecount");
 c.confirmPin=web.hasArg("pinok");c.armed=web.hasArg("armed");
 AudioStatus a=snapshot();
 if(c.armed&&(!a.healthy||!a.lastGood||ms()-a.lastGood>1000||a.calibrating||calRequest.load()!=0||a.active||a.hit||a.qualifyingMs||a.count||latestIncident.load()||outbox.incidentActive||storageFault||!pushHandle||!supervisorHandle)){web.send(409,"text/plain","Geraet unscharf und Audio intakt halten, Testalarm vorher abklingen lassen.");return;}
 if(!hm::valid(c)){badConfig();return;}
 bool keysChanged=strcmp(c.user,cfg.user)||strcmp(c.token,cfg.token)||strcmp(c.ssid,cfg.ssid)||strcmp(c.wifi,cfg.wifi);
 bool toneChanged=c.tone.frequency!=cfg.tone.frequency||c.tone.tolerance!=cfg.tone.tolerance||c.tone.minRms!=cfg.tone.minRms||c.tone.minFraction!=cfg.tone.minFraction||c.tone.minFrames!=cfg.tone.minFrames||c.tone.maxFrames!=cfg.tone.maxFrames||c.tone.offFrames!=cfg.tone.offFrames||c.tone.useHalfFrequency!=cfg.tone.useHalfFrequency||c.alarm.minInterval!=cfg.alarm.minInterval;
 bool calOK=a.quiet.frames>=1500&&a.quiet.errors<=50&&a.quiet.targetPulses==0&&a.alarm.frames>=1500&&a.alarm.errors<=50&&a.alarm.targetPulses>=5;
 if(c.armed&&(keysChanged||toneChanged||(!cfg.armed&&(!lastTestAccepted||!calOK)))){
  web.send(409,"text/plain","Zuerst unscharf speichern, Ruhe (0 Zielimpulse) und Alarm (mindestens 5 Zielimpulse) je 45 s fehlerarm messen, erfolgreichen Test-Push mit aktuellen Zugangsdaten pruefen; danach scharf schalten.");return;
 }
 if(inFlight||symInFlight){web.send(409,"text/plain","Versand laeuft; bitte kurz warten und erneut speichern.");return;}
 if(!saveConfig(c)){storageFault=true;web.send(500,"text/plain","Speichern fehlgeschlagen; nicht neu gestartet.");return;}
 web.send(200,"text/plain","Gespeichert. Neustart in 2 Sekunden. Nach Neustart LAN-Adresse aufrufen. Bei fehlender WLAN-Verbindung startet das Einrichtungs-WLAN.");
 restarting=true;rebootAt=ms()+2000;
}
void calRoute(){
 if(!mutation())return;
 int mode=web.arg("mode").toInt();
 if(cfg.armed||snapshot().calibrating||calRequest.load()!=0||(mode!=1&&mode!=2)){web.send(409,"text/plain","Nur unscharf und ohne laufende Kalibrierung moeglich.");return;}
 calRequest.store(mode); web.send(200,"text/plain","Messung laeuft 45 Sekunden. Danach Startseite aktualisieren.");
}
void testRoute(){
 if(!mutation())return;
 if(!hm::keyValid(cfg.user)||!hm::keyValid(cfg.token)){web.send(409,"text/plain","Zuerst Pushover-Schluessel speichern.");return;}
 for(unsigned i=0;i<outbox.count;++i)if(outbox.items[i].kind==hm::PUSH_TEST){web.send(409,"text/plain","Test-Push bereits eingereiht. Bitte Versand abwarten.");return;}
 if(!addNotice(hm::PUSH_TEST,epoch())){saveOutbox();web.send(503,"text/plain","Warteschlange voll.");return;}
 if(!saveOutbox()){web.send(503,"text/plain","Speicherfehler: Test nur im RAM. Versandversuch kann stattfinden; bei Stromausfall verloeschbar.");return;}
 web.send(200,"text/plain","Test dauerhaft eingereiht. Startseite zeigt Ergebnis. Handy separat pruefen.");
}
void networkRoute(){
 if(!mutation())return;
 if(otaStarted||restarting||!nvsOK){web.send(409,"text/plain","Netzwerk-Konfiguration derzeit nicht speicherbar.");return;}
 if(web.arg("mode")=="dhcp"){
  if(nvs.isKey("netcfg")&&!nvs.remove("netcfg")){networkStorageFault=true;web.send(500,"text/plain","Netzwerk-Konfiguration konnte nicht entfernt werden.");return;}
  // Keep the live configuration intact until a normal reboot; never clear other NVS keys.
  networkStorageFault=false;disableFixedPending=true;web.send(200,"text/plain","DHCP ab naechstem Geraeteneustart. WLAN, Pushover, Symcon und Alarmeinstellungen unveraendert.");return;
 }
 if(web.arg("mode")!="fixed"||!web.hasArg("reserved")||!wifiReady()||fixedApplied||fixedWanted()||web.arg("ip")!=WiFi.localIP().toString()){
  web.send(409,"text/plain","Zuerst aktuelle DHCP-IP im Router reservieren und Seite neu laden.");return;
 }
 hm::FixedNetwork v{};memcpy(v.ssid,cfg.ssid,sizeof v.ssid);
 v.ip=addressBytes(WiFi.localIP());v.mask=addressBytes(WiFi.subnetMask());v.gateway=addressBytes(WiFi.gatewayIP());
 v.dns1=addressBytes(WiFi.dnsIP(0));v.dns2=addressBytes(WiFi.dnsIP(1));
 if(!v.valid()||addressOf(v.ip)!=WiFi.localIP()||!wifiReady()){web.send(400,"text/plain","Aktuelle Netzparameter ungueltig. Keine Aenderung.");return;}
 if(!writeNetwork(v)){networkStorageFault=true;web.send(500,"text/plain","Feste IP konnte nicht sicher gespeichert werden.");return;}
 fixedNetwork=v;disableFixedPending=false;networkStorageFault=false;web.send(200,"text/plain","Feste IP gespeichert. Ab naechstem Kaltstart oder Funk-Neustart aktiv. Keine anderen Einstellungen geaendert.");
}
void startAP(){
 RiskGuard guard(hm::RiskPhase::Radio);
 if(!WiFi.mode(WIFI_AP_STA)){++radioModeFailures;return;}
 if(!apOn){apOn=WiFi.softAP(apName.c_str(),cfg.admin);if(!apOn){Serial.println("Setup-AP konnte nicht gestartet werden.");return;}}
 apUntil=ms()+900000;
 // Setup code is disclosed ONLY on the physically attached USB serial port at initial provisioning
 // or after deliberate long button press; Wi-Fi and Pushover secrets are never printed.
 Serial.printf("Setup-WLAN: %s\nAdresse: http://192.168.4.1/\nBenutzer: admin\nEinrichtungscode: %s\n",apName.c_str(),cfg.admin);
}
void startStation(){
 if(!cfg.ssid[0])return;
 ++wifiAttempts;
 if(wifiConfigApplied&&fixedWanted()!=fixedApplied){WiFi.disconnect(false,false);wifiConfigApplied=false;}
 if(!wifiConfigApplied){
  if(!WiFi.mode(apOn?WIFI_AP_STA:WIFI_STA)){++radioModeFailures;Serial.println("WLAN-Modus fehlgeschlagen");return;}
  WiFi.setAutoReconnect(false); // One recovery state machine owns retries.
  bool wantFixed=fixedWanted();
  // Core 3.3.7 direct STA config avoids the legacy argument-order heuristic.
  if(!WiFi.STA.begin()||!(wantFixed?WiFi.STA.config(addressOf(fixedNetwork.ip),addressOf(fixedNetwork.gateway),addressOf(fixedNetwork.mask),addressOf(fixedNetwork.dns1),addressOf(fixedNetwork.dns2)):WiFi.STA.config())){
   Serial.println("Netzparameter nicht angewendet; Wiederholung geplant");return;
  }
  fixedApplied=wantFixed;wifiConfigApplied=true;
 }
 WiFi.begin(cfg.ssid,cfg.wifi);
}
void manageWifi(){
 RiskGuard guard(hm::RiskPhase::Radio);uint64_t t=ms();
 if(hm::holdsActive(t,radioHoldUntil))return;
 if(!radioStarted){
  if(t<nextRadioStart)return;
  nextRadioStart=t+30000;WiFi.persistent(false);
  if(!WiFi.mode(WIFI_STA)){++radioModeFailures;return;}
  radioStarted=true;WiFi.setAutoReconnect(false);
  if(!cfg.ssid[0]){startAP();autoAPUsed=apOn;}
 }
 if(!webListening&&!wifiRecovery.paused())bindWeb();
 if(!digitalRead(BTN)){
   if(!buttonDown)buttonDown=t?t:1;
   if(!buttonHandled&&t>=buttonDown&&t-buttonDown>=3000&&!wifiRecovery.paused()){buttonHandled=true;startAP();}
 }else{buttonDown=0;buttonHandled=false;}
 if(apOn&&t>=apUntil&&!wifiRecovery.paused()){WiFi.softAPdisconnect(true);WiFi.mode(WIFI_STA);apOn=false;}
 bool connected=wifiReady();transportRecovery.link(t,connected);
 if(connected&&!wasConnected){
  if(!otaStarted&&!restarting)bindWeb(); // Rebind after netif/socket loss.
  symSchedule.reconnect(t);
  if(!backoffServer&&deliveryDegraded)nextSend=std::min(nextSend,t+2000);
  configTime(0,0,"pool.ntp.org","time.cloudflare.com");Serial.printf("LAN-Adresse: %s\n",WiFi.localIP().toString().c_str());}
 if(connected){disconnectedSince=0;autoAPUsed=false;nextAutoAP=0;}
 else {
  if(wasConnected)++wifiDisconnects;
  if(!disconnectedSince)disconnectedSince=t?t:1;
  if(!wifiRecovery.paused()&&!apOn&&!autoAPUsed&&t>=disconnectedSince&&t-disconnectedSince>=60000&&t>=nextAutoAP){
   nextAutoAP=t+30000;startAP();autoAPUsed=apOn;
  }
 }
 wasConnected=connected;
 // Never cycle the radio during an OTA transfer, a running network send or shutdown.
 bool transportDue=connected&&transportRecovery.due(t,epoch()!=0);
 auto action=wifiRecovery.tick(t,connected,cfg.ssid[0]!=0,!otaStarted&&!restarting&&!inFlight&&!symInFlight,transportDue,wifiConfigApplied&&WiFi.STA.connected()&&!connected);
 if(action==hm::WifiRecovery::CONNECT)startStation();
 else if(action==hm::WifiRecovery::RESET_RADIO){
  ++wifiRadioResets;wifiConfigApplied=false;fixedApplied=false;
  if(transportDue){++transportRepairs;transportRecovery.repaired(t);}
  web.stop();webListening=false;
  restoreAP=apOn&&t<apUntil;apOn=false;
  WiFi.disconnect(false,false);if(!WiFi.mode(WIFI_OFF))++radioModeFailures;
  Serial.println("WLAN ohne Verbindung: Funkmodul neu gestartet; Audio bleibt aktiv.");
 }else if(action==hm::WifiRecovery::RESUME_RADIO){
  // The protected setup AP is restored only for the remaining original session.
  if(restoreAP&&t<apUntil){WiFi.mode(WIFI_AP_STA);apOn=WiFi.softAP(apName.c_str(),cfg.admin);}
  if(restoreAP&&!apOn&&t<apUntil){autoAPUsed=false;nextAutoAP=t+30000;}
  restoreAP=false;startStation();bindWeb();
 }
}
// Independent supervisor catches main-task stalls (including slow/blocked HTTP).
void supervisorTask(void*){
 for(;;){
  uint32_t last=mainBeatSec.load();
  if(uint32_t(ms()/1000)-last>90)ESP.restart();
  vTaskDelay(pdMS_TO_TICKS(1000));
 }
}
hm::UpdateReadiness otaReadiness(){
 AudioStatus a=snapshot();uint64_t t=ms();
 hm::UpdateReadiness p;p.armed=cfg.armed;
 p.audioLive=a.healthy&&a.lastGood&&t>=a.lastGood&&t-a.lastGood<1000&&!latestFault.load()&&!outbox.micFaultActive;
 p.alarm=a.active||outbox.incidentActive||latestIncident.load();
 p.qualifying=a.qualifyingMs>0||a.count>0||a.hit;
 p.storageOK=configIntact&&nvsOK&&!storageFault&&queueWritable&&!dirty;
 p.tasksReady=audioHandle&&pushHandle&&supervisorHandle&&notices.load();
 p.calibrating=a.calibrating||calRequest.load()!=0;
 p.busy=inFlight!=0||outbox.count!=0||symInFlight;p.restarting=restarting;return p;
}
void abortOTA(){
 if(otaStarted)Update.abort();
 otaStarted=otaReady=false;otaImage.abort();
}
void otaUpload(){
 HTTPUpload& u=web.upload();
 if(u.status==UPLOAD_FILE_START){
  abortOTA();
  if(!web.authenticate("admin",cfg.admin)||web.arg("csrf")!=csrf||!hm::updateAllowed(otaReadiness()))return;
  const esp_partition_t* part=esp_ota_get_next_update_partition(nullptr);
  uint32_t length=0;
  if(u.name!="firmware"||!part||!u.filename.endsWith(".bin")||!fieldU("size",1024,hm::MAX_APP_SIZE,length)||!otaImage.begin(length,part->size))return;
  // Exact declared size; ESP-IDF validates the complete app at activation.
  otaStarted=Update.begin(length,U_FLASH);otaLastWrite=ms();if(otaStarted)ledDesired.store(uint8_t(hm::LedState::Boot));
 }else if(u.status==UPLOAD_FILE_WRITE&&otaStarted){
  petMain();otaLastWrite=ms();drainNotices();
  if(!hm::updateAllowed(otaReadiness())||!otaImage.append(u.buf,u.currentSize)||Update.write(u.buf,u.currentSize)!=u.currentSize){abortOTA();web.client().stop();}
 }else if(u.status==UPLOAD_FILE_END&&otaStarted){
  otaReady=otaImage.complete()&&hm::updateAllowed(otaReadiness());if(!otaReady)abortOTA();
 }else if(u.status==UPLOAD_FILE_ABORTED)abortOTA();
}
void otaFinish(){
 if(!mutation()){abortOTA();return;}
 // A truncated upload, unrelated application, or new alarm cannot activate a slot.
 if(!otaReady||!otaStarted||!otaImage.complete()||!hm::updateAllowed(otaReadiness())||!Update.end(false)){
  abortOTA();web.send(409,"text/plain","OTA abgelehnt: unvollstaendige/falsche App oder Ueberwachung nicht in Ruhe. Keine neue Firmware aktiviert.");return;
 }
 otaStarted=otaReady=false;web.send(200,"text/plain","Firmware installiert. Neustart in 2 Sekunden.");restarting=true;rebootAt=ms()+2000;
}
// Read-only and machine-readable, only via physically attached USB. No credentials.
void updateHealthRoute(){
 if(!auth())return;
 auto s=otaReadiness();const esp_partition_t* part=esp_ota_get_running_partition();
 bool ready=s.audioLive&&s.storageOK&&s.tasksReady&&!s.calibrating&&!s.restarting&&wifiReady()&&epoch()!=0&&hardwareWatchdogOK&&ledHandle&&ledDriverOK.load()&&!ledFault()&&symConfigOK&&(!symCfg.enabled||(symJournalOK&&!symSchedule.stale(ms())))&&(!cfg.armed||(hm::keyValid(cfg.user)&&hm::keyValid(cfg.token)));
 String body="{\"version\":\""+String(VERSION)+"\",\"boot\":\""+bootId+"\",\"slot\":"+String(part?part->address:0)+",\"armed\":"+String(cfg.armed)+",\"ready\":"+String(unsigned(ready))+",\"allowed\":"+String(unsigned(hm::updateAllowed(s)))+"}";
 web.sendHeader("Cache-Control","no-store");web.send(200,"application/json",body);
}
void serialHealth(){
 auto s=otaReadiness();const esp_partition_t* running=esp_ota_get_running_partition();
 Serial.printf("HMHEALTH version=%s identity=%s armed=%u audio=%u wifi=%u ntp=%u push=%u storage=%u tasks=%u alarm=%u candidate=%u ota=%u offset=%08lx pending=%u ip=%s\n",
 VERSION,hm::APP_ID,unsigned(cfg.armed),unsigned(s.audioLive),unsigned(wifiReady()),unsigned(epoch()!=0),unsigned(hm::keyValid(cfg.user)&&hm::keyValid(cfg.token)),
 unsigned(s.storageOK),unsigned(s.tasksReady),unsigned(s.alarm),unsigned(s.qualifying),unsigned(esp_ota_get_next_update_partition(nullptr)!=nullptr),running?(unsigned long)running->address:0UL,unsigned(outbox.count),radioStarted?WiFi.localIP().toString().c_str():"0.0.0.0");
}
void retryMissingTasks(){
 // Handles are only created here (and the LED at early boot); never delete
 // a live task or queue. Failure of an auxiliary task must not reset audio.
 if(!notices.load())notices.store(xQueueCreate(32,sizeof(hm::Notice)));
 if(!pushHandle){
  if(!pushJobs)pushJobs=xQueueCreate(1,sizeof(NetJob));
  if(!pushResults)pushResults=xQueueCreate(1,sizeof(PushResult));
  if(pushJobs&&pushResults&&xTaskCreatePinnedToCore(pushTask,"hm_push",18432,nullptr,1,&pushHandle,0)!=pdPASS)pushHandle=nullptr;
 }
 if(!supervisorHandle&&xTaskCreatePinnedToCore(supervisorTask,"hm_supervise",4096,nullptr,2,&supervisorHandle,0)!=pdPASS)supervisorHandle=nullptr;
 if(!ledHandle&&xTaskCreatePinnedToCore(statusLedTask,"hm_led",3072,nullptr,1,&ledHandle,0)!=pdPASS)ledHandle=nullptr;
 if(!audioHandle){
  restoredIncident=cfg.armed&&outbox.incidentActive;restoredMicFault=cfg.armed&&outbox.micFaultActive;
  audioStartedAt=ms();
  if(xTaskCreatePinnedToCore(audioTask,"hm_audio",12288,nullptr,3,&audioHandle,1)!=pdPASS){
   audioHandle=nullptr;
   if(cfg.armed&&!outbox.micFaultActive){latestFault.store(true);addNotice(hm::PUSH_MIC_FAULT,epoch());saveOutbox();}
  }
 }
}
bool dailyAudioQuiet(const AudioStatus& a,uint64_t t){
 return a.healthy&&a.lastGood&&t>=a.lastGood&&t-a.lastGood<500&&!a.active&&!a.hit&&
        !a.count&&!a.qualifyingMs&&!a.calibrating&&!calRequest.load()&&!latestIncident.load()&&
        !latestFault.load()&&!outbox.incidentActive&&!outbox.micFaultActive;
}
hm::DailyInputs dailyInputs(uint64_t t){
 AudioStatus a=snapshot();t=ms();
 hm::DailyInputs r{};r.uptime=t;r.armed=cfg.armed;r.clockFresh=freshDailyClock(t);
 r.quiet=dailyAudioQuiet(a,t);
 r.quietAge=dailyQuietSince&&t>=dailyQuietSince?t-dailyQuietSince:0;
 r.healthy=audioHandle&&pushHandle&&supervisorHandle&&notices.load()&&hardwareWatchdogOK&&ledHandle&&ledDriverOK.load()&&!ledFault()&&!deliveryDegraded;
 r.network=wifiReady()&&webListening&&!apOn&&!wifiRecovery.paused();
 // Require a recent authenticated, successful heartbeat, beyond one second
 // to guarantee a distinct new boot timestamp on a normally synced clock.
 uint64_t age=symSchedule.age(t);
 r.symConfirmed=!symCfg.enabled||(symConfigOK&&symJournalOK&&symHttp==200&&age>=2000&&age<90000);
 r.storage=dailyStorageOK&&nvsOK&&configIntact&&!storageFault&&!networkStorageFault&&queueWritable&&!dirty;
 r.workersIdle=!inFlight&&!symInFlight&&!outbox.count&&!queueDrops.load()&&notices.load()&&uxQueueMessagesWaiting(notices.load())==0;
 r.serviceIdle=!otaStarted&&!restarting&&!buttonDown;
 return r;
}
void manageDailyRestart(uint64_t t){
 AudioStatus a=snapshot();t=ms();
 if(dailyAudioQuiet(a,t)){if(!dailyQuietSince)dailyQuietSince=t?t:1;}else dailyQuietSince=0;
 if(t<nextDailyCheck)return;
 nextDailyCheck=t+1000;
 auto now=epoch();auto local=hm::berlinTime(now);
 if(!hm::dailyWindow(local,lastDailyAttemptEpoch))return;
 if(!hm::dailyReady(dailyInputs(t))){dailyStatus="05:30: Schutzbedingung nicht erfuellt";return;}
 // One persistent date marker before restart, never modify existing NVS records.
 // Crash or clock rollback cannot produce a reboot loop.
 if(nvs.putUInt("dailyreset",now)!=sizeof(uint32_t)||nvs.getUInt("dailyreset",UINT32_MAX)!=now){
  dailyStorageOK=false;dailyStatus="Tagesneustart gesperrt: Marker nicht gespeichert";return;
 }
 lastDailyAttemptEpoch=now;
 drainNotices();
 if(!hm::dailyWindow(hm::berlinTime(epoch()),0)||!hm::dailyReady(dailyInputs(ms()))){
  dailyStatus="Neustart abgebrochen: Zustand geaendert; heute nicht wiederholen";return;
 }
 dailyStatus="Geplanter Neustart 05:30";
 Serial.println("HM DAILY RESTART 05:30: Audio ruhig, Versand leer, Einstellungen unveraendert");
 retainedRiskPhase=uint32_t(hm::RiskPhase::Idle);
 retainedPlannedRestart=PlannedRestartMagic;
 ESP.restart();
}
void setup(){
 Serial.begin(115200);Serial.printf("HM BOOT %s reset=%d\n",VERSION,int(esp_reset_reason()));
 readCrashGuard();startHardwareWatchdog();petMain();
 esp_sntp_set_time_sync_notification_cb(ntpSyncCallback);
 pinMode(BTN,INPUT_PULLUP);
 if(xTaskCreatePinnedToCore(statusLedTask,"hm_led",3072,nullptr,1,&ledHandle,0)!=pdPASS)ledHandle=nullptr;
 Serial.println("HM BOOT NVS");loadState();readNetwork();Serial.println("HM BOOT NVS fertig");csrf=randomHex(16);bootId=randomHex(8);apName="HEIZOMAT-"+String(uint32_t(ESP.getEfuseMac()&0xffffff),HEX);
 petMain();
 retryMissingTasks();Serial.println("HM BOOT Tasks gestartet");
 // Audio and storage are running before manageWifi may initialize the radio.
 web.on("/",HTTP_GET,home);web.on("/status",HTTP_GET,statusRoute);web.on("/report",HTTP_GET,[]{if(auth()){web.sendHeader("Cache-Control","no-store");web.send(200,"text/plain; charset=utf-8",report());}});
 web.on("/setup-ap",HTTP_POST,[]{if(!mutation())return;startAP();web.send(apOn?200:503,"text/plain",apOn?"Einrichtungs-WLAN aktiv (15 Minuten).":"Einrichtungs-WLAN konnte nicht gestartet werden.");});
 web.on("/network",HTTP_POST,networkRoute);
 web.on("/ota",HTTP_POST,otaFinish,otaUpload);web.on("/update-health",HTTP_GET,updateHealthRoute);
 web.on("/symcon-status",HTTP_GET,symconStatusRoute);web.on("/symcon",HTTP_POST,symconSave);web.on("/save",HTTP_POST,saveRoute);web.on("/cal",HTTP_POST,calRoute);web.on("/test",HTTP_POST,testRoute);
 web.onNotFound([]{web.send(404,"text/plain","Nicht gefunden");});
 Serial.printf("HEIZOMAT MONITOR %s: %s\n",VERSION,cfg.armed?"SCHARF - nur zusaetzliche Information":"UNSCHARF - Testmodus");
 Serial.println("Taste 3 Sekunden halten fuer Einrichtung. Serieller Befehl: report");
}
void loop(){
 petMain();
 drainNotices();manageReminder();
 manageWifi();checkSymConfig(ms());publishLed();sendOne();
 if(webListening&&!wifiRecovery.paused()){
  RiskGuard guard(hm::RiskPhase::Web);web.handleClient();
 }
 if(otaStarted&&ms()-otaLastWrite>15000)abortOTA();
 drainNotices();publishLed();
 uint64_t t=ms();
 manageDailyRestart(t);
 if(restarting&&t>=rebootAt){drainNotices();saveOutbox();ESP.restart();}
 AudioStatus a=snapshot();
 static uint64_t nextTaskRetry=30000;
 if(t>=nextTaskRetry){
  nextTaskRetry=t+30000;
  if(!notices.load()||!audioHandle||!pushHandle||!supervisorHandle||!ledHandle)retryMissingTasks();
 }
 if(audioHandle&&((a.beat&&t>=a.beat&&t-a.beat>30000)||(!a.beat&&t>=audioStartedAt&&t-audioStartedAt>30000))){
  if(cfg.armed){addNotice(hm::PUSH_MIC_FAULT,epoch());saveOutbox();}
  Serial.println("Audio-Task haengt; Wiederanlauf.");delay(100);ESP.restart();
 }
 if(t-lastPrint>=5000&&Serial){
  lastPrint=t;Serial.printf("audio=%d rms=%.1f peak=%.0f wide=%.0f pulses=%lu alarm=%d WLAN=%d Q=%u\n",a.healthy,a.rms,a.peakHz,a.wideHz,(unsigned long)a.pulses,a.active,wifiReady(),outbox.count);
 }
 static char cmd[24];static unsigned pos=0;static bool overflow=false;
 for(unsigned i=0;i<64&&Serial.available();++i){
  char ch=Serial.read();
  if(ch=='\n'||ch=='\r'){cmd[pos]=0;if(!overflow&&!strcmp(cmd,"report"))Serial.println(report());else if(!overflow&&!strcmp(cmd,"health"))serialHealth();pos=0;overflow=false;}
  else if(!overflow&&pos<sizeof cmd-1)cmd[pos++]=ch;else overflow=true;
 }
 delay(5);
}


