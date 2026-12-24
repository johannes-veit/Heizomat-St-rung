#include "../libs/firmware/HeizomatMonitor/DeviceConfig.h"
#include <iostream>
#include <stdexcept>
#include <random>
#include <cstring>
#include <string>
using namespace hm;
int passed=0;
void check(bool b,const char* s){if(!b)throw std::runtime_error(s);++passed;std::cout<<"PASS "<<s<<"\n";}
int main(){
 DeviceConfig d;strcpy(d.admin,"0123456789abcdef");
 static_assert(sizeof(bool)==sizeof(uint8_t),"old layout compatibility");
 check(valid(d),"default config");
 {Alarm a(d.alarm);for(int i=0;i<150;++i){auto t=i*2000;a.tick(t);a.pulse(t);}
 a.dataGap(299000,true);check(a.qualifying()&&a.pulse(300000)==ALARM,"short audio gap retains valid five minute candidate");}
 {Alarm a(d.alarm);for(int i=0;i<150;++i)a.pulse(i*2000);a.dataGap(299000,false);
 check(!a.qualifying()&&a.pulse(300000)==NONE,"long unreliable audio resets full duration");}
 {Alarm a(d.alarm);a.pulse(0);a.dataGap(6100,true);
 check(!a.qualifying(),"short glitch cannot bridge actual excessive pulse gap");}
 {Alarm a(d.alarm);a.restoreActive(0);check(a.isActive(),"restored latch starts active");bool duplicate=false;for(int i=1;i<=200;++i)duplicate|=a.pulse(i*2000)==ALARM;check(!duplicate,"no duplicate after active reboot");
 check(a.tick(459999)==NONE&&a.tick(460000)==QUIET,"healthy silence clears restored alarm");
 for(int i=0;i<150;++i)a.pulse(500000+i*2000);
 check(a.pulse(800000)==ALARM,"second incident after clear");}
 {Alarm a(d.alarm);a.restoreActive(0);a.dataGap(59999,true);check(a.tick(60000)==NONE,"even short missing audio cannot clear restored alarm");}
 {AudioHealth h;for(uint64_t t=0;t<=1000;t+=20)h.update(t,true);
 auto a=h.update(1020,false);check(a.preserve&&!a.usable&&!a.fault,"20ms dropout preserved");
 check(h.update(1040,true).usable,"quick recovery immediate");
 a=h.update(1400,false);check(!a.preserve&&!a.usable,"long gap loses qualification");
 check(!h.update(6380,false).fault&&h.update(6400,false).fault,"one fault after 5s");
 check(!h.update(6410,false).fault,"no repeat fault");
 check(h.update(11400,false).reinit,"persistent input failure recovery");
 check(!h.update(11500,true).usable,"require new healthy run");
 for(uint64_t t=11520;t<12500;t+=20)h.update(t,true);
 a=h.update(12500,true);check(a.usable&&a.recovered,"recovery notice once");
 check(!h.update(12520,true).recovered,"no recovery duplicates");}
 {AudioHealth h;for(uint64_t t=0;t<=1000;t+=20)h.update(t,true);
 check(!h.update(1400,true).usable,"late valid frame cannot skip recovery");}
 {AudioHealth h;for(uint64_t t=0;t<=1000;t+=20)h.update(t,true);
 bool failed=false,fault=false;for(uint64_t t=1020;t<=10000;t+=20){auto a=h.update(t,(t/20)%2==0);failed|=!a.usable&&!a.preserve;fault|=a.fault;}
 check(failed&&fault,"50 percent intermittent frame loss becomes explicit microphone fault");}
 {PulseGate g(d.tone);for(int i=0;i<25;i++)g.frame(true);for(int i=0;i<7;i++)g.frame(false);for(int i=0;i<25;i++)g.frame(true);
 for(int i=0;i<7;i++)g.frame(false);
 check(g.frame(false)&&g.lastFrames==57,"short internal gap included in elapsed pulse duration");}
 {PulseGate g(d.tone);for(int j=0;j<20;j++){g.frame(true);for(int i=0;i<6;i++)g.frame(false);}
 for(int i=0;i<7;i++)g.frame(false);
 check(!g.frame(false),"sparse repeated clicks cannot pass pulse gate");}
 {PulseGate g(d.tone);for(int j=0;j<6;j++){for(int i=0;i<10;i++)g.frame(true);for(int i=0;i<7;i++)g.frame(false);}
 check(!g.frame(false),"overlong interrupted tone rejected by elapsed span");}
 {Outbox q;check(q.startAlarm(1000)&&q.incidentActive&&q.count==1,"alarm atomically latched and queued");
 Outbox copy=q;check(copy.valid()&&copy.incidentActive,"persistent latch round trip");check(copy.startAlarm(1100)&&copy.count==1,"restored latch deduplicates");
 copy.pop();check(copy.count==0&&copy.incidentActive,"delivery retains incident latch");copy.endAlarm();check(copy.startAlarm(2000)&&copy.count==1&&copy.items[0].id==2,"new alarm after clear");}
 {Outbox q;check(q.startMicFault(1000)&&q.micFaultActive&&q.count==1,"persistent microphone fault");Outbox copy=q;check(copy.startMicFault(2000)&&copy.count==1,"no duplicate microphone fault after reboot");AudioHealth h(true);for(uint64_t t=0;t<1000;t+=20)h.update(t,true);check(h.update(1000,true).recovered,"restored fault recovers after healthy samples");check(copy.endMicFault(3000)&&copy.count==2&&!copy.micFaultActive,"single recovery event");}
 {Outbox q;for(int i=0;i<12;i++)check(q.add(PUSH_TEST,1),"test slot");check(!q.add(PUSH_TEST,1),"test cannot exhaust alarm reserve");
 for(int i=0;i<4;i++)check(q.add(PUSH_ALARM,1),"reserved alarm slot");
 auto head=q.items[0].id;check(q.add(PUSH_ALARM,2)&&q.count==16&&q.items[0].id==head&&q.lost==2,"alarm evicts lower priority without touching in-flight head");
 check(q.valid(),"priority queue remains valid");}
 {Outbox q;q.next=UINT32_MAX;check(q.add(PUSH_ALARM,0)&&q.add(PUSH_ALARM,0)&&q.items[1].id==1,"ID wrap skips zero");q.next=1;check(q.add(PUSH_ALARM,0)&&q.items[2].id==2,"ID wrap skips existing ID");q.lost=UINT32_MAX;q.lose(5);check(q.lost==UINT32_MAX,"loss counter saturates");}
 for(const char* x: {"{\"error\":{\"status\":1}}","{\"status\":1","{\"status\":1}junk","{\"status\":1,\"status\":0}","{\"status\":1,\"x\":[}","{\"status\":01}","{\"status\":1e0}","{\"status\":\"1\"}","{\"message\":\"status:1\"}","{\"status\":1,\"x\":\"\\q\"}"})check(!acceptedResponse(x),"malformed or nested success denied");
 check(acceptedResponse("{\"request\":\"abc\",\"nested\":{\"x\":[1,true,null]},\"status\":1}"),"valid complete API object accepted");
 std::mt19937 rng(193);for(unsigned i=0;i<10000;i++){std::string x;for(unsigned j=0,n=rng()%128;j<n;j++)x+=char(32+rng()%95);acceptedResponse(x.c_str());}
 check(true,"10000 random response inputs");
 d.tone.useHalfFrequency=2;check(!valid(d),"invalid persistent boolean rejected");d.tone.useHalfFrequency=1;d.alarm.useCount=2;check(!valid(d),"invalid persisted rule boolean rejected");d.alarm.useCount=0;
 // Accelerated 72h state-machine endurance; roughly 13 million frame ticks.
 {Alarm a(d.alarm);PulseGate g(d.tone);unsigned alerts=0,clears=0;
  uint64_t frame=0;for(unsigned hour=0;hour<72;++hour){
   for(unsigned k=0;k<180000;++k){uint64_t t=frame++*20;bool hit=(hour%3==0&&k<20000&&(k%100)<50);
    if(a.tick(t)==QUIET)++clears;
    if(g.frame(hit)&&a.pulse(t)==ALARM)++alerts;
   }
  }
  check(alerts==24&&clears==24&&!a.isActive(),"72h accelerated repeated alarm/quiet state test");
 }
 std::cout<<"TOTAL "<<passed<<" PASS\n";
}
