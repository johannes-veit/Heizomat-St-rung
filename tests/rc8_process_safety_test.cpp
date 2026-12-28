#include "ProcessSafety.h"
#include "DeviceConfig.h"
#include "SymconCore.h"
#include "WifiRecovery.h"
#include "LedStatus.h"
#include "StatusView.h"
#include "UpdateSafety.h"
#include <cassert>
#include <cstdio>
using namespace hm;
int main(){
 // A real power cycle ignores uninitialized/stale RTC RAM.
 assert(!bootHolds(uint32_t(RiskPhase::Radio),false).radio);
 assert(!bootHolds(0x1234,true).radio);
 auto h=bootHolds(uint32_t(RiskPhase::Radio),true);
 assert(h.radio==600000&&!h.web&&holdsActive(599999,h.radio)&&!holdsActive(600000,h.radio));
 h=bootHolds(uint32_t(RiskPhase::Web),true);
 assert(h.web==120000&&!h.radio&&holdsActive(119999,h.web)&&!holdsActive(120000,h.web));
 // A damaged/restored configuration never silently clears an active incident.
 assert(!mayDiscardStoredIncident(false,false)&&!mayDiscardStoredIncident(false,true));
 assert(!mayDiscardStoredIncident(true,true)&&mayDiscardStoredIncident(true,false));
 PanelInput p{};p.configFault=true;
 assert(panelState(p)==PanelState::Unavailable);
 p.alarm=true;assert(panelState(p)==PanelState::Alarm);
 p.configFault=false;assert(panelState(p)==PanelState::Unarmed);
 p.armed=true;assert(panelState(p)==PanelState::Alarm);
 p.alarm=false;p.audioLive=true;p.servicesReady=false;assert(panelState(p)==PanelState::Unavailable);
 p.servicesReady=true;assert(panelState(p)==PanelState::Clear);
 assert(supervisedLed(LedState::Normal,true,false)==LedState::TechnicalDisconnected);
 assert(supervisedLed(LedState::Alarm,true,false)==LedState::AlarmDisconnected);
 assert(supervisedLed(LedState::Normal,true,true)==LedState::AlarmDisconnected);
 assert(supervisedLed(LedState::Normal,false,false)==LedState::Normal);
 // Pathological audio must never be treated as quiet.
 int16_t samples[320]{};bool clipped=false;
 assert(!frameIntegrity(samples,320,clipped)&&!clipped);
 for(int i=0;i<320;i++)samples[i]=int16_t(i%13-6);
 assert(frameIntegrity(samples,320,clipped)&&!clipped);
 samples[0]=32767;assert(frameIntegrity(samples,320,clipped)&&clipped);
 for(int i=0;i<32;i++)samples[i]=(i&1)?32767:-32768;
 assert(!frameIntegrity(samples,320,clipped)&&clipped);
 // Existing persistent ABI, alarm timing and OTA gate.
 static_assert(sizeof(DeviceConfig)==256,"NVS config changed");
 static_assert(LEGACY_QUEUE_SIZE==208,"NVS outbox changed");
 Alarm a;Config c;c.useCount=0;c.useTime=1;c.maxGap=6000;c.minInterval=1000;
 Alarm tuned(c);
 for(uint64_t t=1000;t<=301000;t+=1000){
  auto ev=tuned.pulse(t);
  assert(ev==(t==301000?ALARM:NONE));
 }
 tuned.dataGap(320000,false);assert(tuned.isActive());
 UpdateReadiness u;u.audioLive=u.storageOK=u.tasksReady=true;assert(updateAllowed(u));
 u.qualifying=true;assert(!updateAllowed(u));u.qualifying=false;u.alarm=true;assert(!updateAllowed(u));
 puts("PASS: RTC crash holds, persistent alarm policy, status truthfulness, clipping, 5min alarm and OTA guard");
}
