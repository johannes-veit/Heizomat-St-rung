#include "SymconCore.h"
#include "DeviceConfig.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
using namespace hm;
int main(int argc,char**argv){
 SymConfig c;assert(scValid(c));c.enabled=1;assert(!scValid(c));
 strcpy(c.url,"https://a0b1c2.ipmagic.de/hook/jvheizomat");memset(c.secret,'a',64);assert(scValid(c));
 for(const char* x: {"http://a.ipmagic.de/hook/jvheizomat","https://ipmagic.de/hook/jvheizomat","https://a.ipmagic.de.evil.test/hook/jvheizomat","https://a.ipmagic.de:443/hook/jvheizomat","https://a.ipmagic.de/hook/jvheizomat?secret=foo","https://a.ipmagic.de@evil.com/hook/jvheizomat","https://127.0.0.1/hook/jvheizomat","https://a.ipmagic.de/hook/jvheizomat/","https://-a.ipmagic.de/hook/jvheizomat","https://a.b.ipmagic.de/hook/jvheizomat","https://a.ipmagic.de/hook/other"})assert(!scURL(x));
 c.secret[0]='G';assert(!scValid(c));c.secret[0]='a';assert(scValid(c));
 SymConfig paired;std::string code=std::string("JVH1|")+c.url+"|"+c.secret;
 assert(scPairing(code.c_str(),paired)&&scValid(paired)&&paired.enabled==1&&!memcmp(&c,&paired,sizeof c));
 assert(!scPairing("JVH1|https://evil.com/hook/jvheizomat|aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",paired));
 assert(!scPairing("JVH1|bad|short",paired));assert(!scPairing((code+"|extra").c_str(),paired));
 SymConfig c2=c;assert(scValid(c2)&&!memcmp(&c,&c2,sizeof c));
 static_assert(sizeof(DeviceConfig)==256,"NVS config ABI");
 static_assert(sizeof(Outbox)==220,"Pushover ABI");
 static_assert(sizeof(SymConfig)==264,"Symcon config ABI");
 static_assert(sizeof(SymJournal)==12,"Journal ABI");
 SymJournal j;assert(j.valid());j.alarm(1798000000);SymJournal persisted=j;j=persisted;assert(j.count==1&&j.lastAlarm==1798000000);
 j.count=UINT32_MAX;j.alarm(1798000010);assert(j.count==UINT32_MAX&&j.lastAlarm==1798000010);
 assert(scPauseActive(1800000900,1800000000,1000));assert(!scPauseActive(1800000900,1800000900,300000));
 assert(scPauseActive(1,1800000000,899999));assert(!scPauseActive(1,1800000000,900000));assert(!scPauseActive(0,0,0));
 SymState state;state.armed=state.audio=state.storage=state.pushOK=state.journalOK=1;
 SymSchedule sched;assert(sched.due(0,state,true));sched.start(0,state);sched.finish(1000,true);
 assert(!sched.stale(1000));assert(!sched.due(60999,state,true));assert(sched.due(61000,state,true));
 state.alarm=1;state.alarms=1;state.lastAlarm=1798000020;
 assert(!sched.due(4999,state,true));assert(sched.due(5000,state,true));
 sched.start(5000,state);sched.finish(6000,false);
 assert(!sched.due(15999,state,true));assert(sched.due(16000,state,true));
 sched.start(16000,state);sched.finish(17000,false,120);
 state.audio=0;assert(!sched.due(136999,state,true));sched.reconnect(20000);assert(!sched.due(136999,state,true));assert(sched.due(137000,state,true));
 // Successful minute heartbeat for 7 days, no duplicate, no NVS writes for heartbeats.
 SymSchedule live;state.audio=1;state.alarm=0;unsigned sent=0;
 for(uint64_t t=0;t<7ULL*86400000;t+=1000)if(live.due(t,state,true)){live.start(t,state);live.finish(t,true);++sent;}
 assert(sent==10080&&live.age(7ULL*86400000)==60000);
 // 24h endpoint outage, retries bounded, changes coalesced, reconnect succeeds.
 SymSchedule offline;unsigned attempts=0;uint64_t last=0;
 for(uint64_t t=0;t<86400000;t+=1000){
   if(offline.due(t,state,t<3600000||t>=7200000)){
     if(attempts){assert(t-last>=SC_MIN_MS);}last=t;++attempts;offline.start(t,state);offline.finish(t,false);
   }
 }
 assert(attempts>500&&attempts<750&&offline.stale(86400000));
 offline.reconnect(86400000);assert(offline.due(86405000,state,true));offline.start(86405000,state);offline.finish(86406000,true);assert(!offline.stale(86406000));
 // A historical queued alarm does not get the same priority as the current first alarm.
 Outbox q;Notice old;old.id=1;old.kind=PUSH_ALARM;Notice current;current.id=2;current.kind=PUSH_ALARM;
 q.incidentActive=1;q.series.pendingId=2;assert(!q.isCurrentFirstAlarm(old)&&q.isCurrentFirstAlarm(current));
 q.series.accepted=1;assert(!q.isCurrentFirstAlarm(current));
 // The overdue slot cannot bypass Retry-After or run continuously
 // between failed attempts; a recovered connection gets periodic service.
 SymSchedule fair;assert(fair.overdueSlot(0,state,true));fair.start(0,state);fair.finish(1000,true);
 assert(!fair.overdueSlot(89999,state,true));assert(fair.overdueSlot(90000,state,true));
 fair.start(90000,state);fair.finish(91000,false,120);
 assert(!fair.overdueSlot(180000,state,true));assert(fair.overdueSlot(211000,state,true));
 assert(fair.waitMs(200000)==11000);
 SymFrame f;f.state=state;f.state.alarm=1;f.state.alarms=7;f.state.lastAlarm=1798000000;f.state.accepted=3;f.epoch=1798000060;f.seq=42;strcpy(f.boot,"0123456789abcdef");
 char payload[512];assert(scPayload(f,"0.2.5-RC3",payload,sizeof payload));
 char tiny[20];assert(!scPayload(f,"0.2.5-RC3",tiny,sizeof tiny));
 if(argc==2&&std::string(argv[1])=="payload"){puts(payload);return 0;}
 printf("PASS: Symcon URL / secret validation, ABI unchanged (cfg=%zu, queue=%zu, symcfg=%zu, journal=%zu), watchdog quarantine, state change, rate-limit and retry, 7 days %u heartbeats, 24h outage %u bounded attempts, reconnect; bounded exact JSON payload.\n",sizeof(DeviceConfig),sizeof(Outbox),sizeof(SymConfig),sizeof(SymJournal),sent,attempts);
}
