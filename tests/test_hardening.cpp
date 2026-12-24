#include "DeviceConfig.h"
#include "SymconCore.h"
#include <cassert>
#include <cstdio>
using namespace hm;
int main(){
 Outbox q;
 assert(q.add(PUSH_TEST,1));
 uint32_t test=q.items[0].id;
 assert(q.startMicFault(2));
 assert(q.startAlarm(3));uint32_t alarm=q.series.pendingId;
 assert(!q.promoteAlarm(test)&&q.items[0].id==test);
 assert(q.promoteAlarm(0)&&q.items[0].id==alarm&&q.items[1].id==test&&q.valid());
 assert(q.acceptSeries(alarm,4));q.pop();
 assert(q.valid()&&q.items[0].id==test);
 q.endAlarm();assert(q.startAlarm(5));
 uint32_t newer=q.series.pendingId;assert(q.promoteAlarm(0)&&q.items[0].id==newer&&q.valid());
 q.endAlarm();assert(q.promoteAlarm(0)==false&&q.items[0].kind==PUSH_ALARM);
 assert(netPauseDeadline(0)==1&&netPauseDeadline(1800000000)==1800000900);
 assert(scPauseActive(1800000900,0,1000)); // NTP not yet synchronized
 assert(scPauseActive(1800000900,1800000001,300000));
 assert(!scPauseActive(1800000900,1800000900,300000));
 assert(!scPauseActive(1,0,900000));
 // Simulate watchdog restarts in both channels, then continuous alarm
 // qualification during the quarantine (no audio restart in that window).
 uint32_t pushPause=netPauseDeadline(1800000000);
 uint32_t symPause=netPauseDeadline(1800000060);
 Alarm a(Config{});
 unsigned pulses=0;bool gotAlarm=false;
 for(uint64_t ms=1000;ms<=305000;ms+=2000){
   const uint32_t now=1800000061+ms/1000;
   assert(scPauseActive(pushPause,now,ms)&&scPauseActive(symPause,now,ms));
   a.tick(ms);auto e=a.pulse(ms);++pulses;if(e==ALARM)gotAlarm=true;
 }
 // Explicit five-minute time-only configuration; default Alarm::Config also
 // has count active, so check exact threshold separately.
 Config c;c.useCount=0;Alarm timeOnly(c);
 for(uint64_t ms=1000;ms<301000;ms+=2000){timeOnly.tick(ms);assert(timeOnly.pulse(ms)==NONE);}
 assert(timeOnly.pulse(301000)==ALARM);
 assert(gotAlarm&&pulses>150);
 printf("PASS: priority without in-flight mutation, ABI/queue invariants, NTP-independent dual-channel quarantine, uninterrupted five-minute qualification.\n");
}
