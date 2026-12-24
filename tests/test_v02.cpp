#include "../libs/firmware/HeizomatMonitor/DeviceConfig.h"
#include <iostream>
#include <stdexcept>
#include <cmath>
#include <random>
using namespace hm;
int passed=0;
void check(bool b,const char* s){if(!b)throw std::runtime_error(s);++passed;std::cout<<"PASS "<<s<<"\n";}
int main(){
 DeviceConfig d;strcpy(d.admin,"0123456789abcdef");
 check(valid(d),"factory config unscharf valid");
 check(d.alarm.useTime&&!d.alarm.useCount&&d.alarm.duration==300000,"default only 5 min, count disabled");
 check(d.tone.frequency==5075&&d.tone.tolerance==250&&d.tone.useHalfFrequency&&d.tone.minFrames==25&&d.tone.maxFrames==85&&d.tone.offFrames==8&&d.alarm.maxGap==6000&&d.alarm.minInterval==1000,"measured video defaults");
 {Alarm a(d.alarm);bool all=true;for(int i=0;i<150;i++){a.tick(i*2000);all=all&&(a.pulse(i*2000)==NONE);}check(all,"150 pulses before 300s never trigger default");check(a.pulse(300000)==ALARM,"first eligible 300s pulse triggers");check(a.pulse(302000)==NONE,"single push per incident");check(a.tick(361999)==NONE&&a.tick(362000)==QUIET,"60s healthy absence re-arms");}
 {Alarm a(d.alarm);for(int i=0;i<150;i++)a.pulse(i*2000);a.tick(300000);check(!a.isActive(),"no duration event on tick alone");a.dataGap(299000);check(a.pulse(300000)==NONE,"dropout resets full qualification");}
 {Alarm a(d.alarm);for(int i=0;i<151;i++)a.pulse(i*2000);check(a.isActive(),"active before dropout");for(uint64_t t=302000;t<=500000;t+=1000)a.dataGap(t);check(a.tick(500000)==NONE&&a.isActive(),"continuous audio gap never clears");check(a.tick(559999)==NONE&&a.tick(560000)==QUIET,"clear only after healthy interval");}
 {Config c=d.alarm;c.useCount=true;Alarm a(c);Event e=NONE;for(int i=0;i<50;i++)e=a.pulse(i*2000);check(e==ALARM,"optional count OR mode early");}
 {Config c=d.alarm;c.useTime=false;c.useCount=true;c.minInterval=1000;c.count=3;Alarm a(c);a.pulse(0);a.pulse(100);a.pulse(200);check(!a.isActive()&&a.count()==1,"min interval ignores glitches");a.pulse(1000);check(a.pulse(2000)==ALARM,"valid period still counted");}
 {Alarm a(d.alarm);uint64_t t=UINT64_C(0xffffffff)-1000;for(int i=0;i<=60;i++)a.pulse(t+i*5000);check(a.isActive(),"time beyond 32-bit millis wrap");}
 {DeviceConfig c=d;c.armed=1;check(!valid(c),"arming denied unless calibrated and push configured");c.confirmPin=1;strcpy(c.ssid,"Test");strcpy(c.user,"123456789012345678901234567890");strcpy(c.token,"abcdefghijklmnopqrstuvwxyz1234");check(valid(c),"valid armed config");c.tone.frequency=NAN;check(!valid(c),"nonfinite input rejected");}
 {DeviceConfig c=d;c.alarm.clear=1000;check(!valid(c),"clearing shorter than gap rejected");c=d;c.alarm.useTime=false;c.alarm.useCount=false;check(!valid(c),"all alarm rules disabled rejected");c=d;memset(c.admin,'x',sizeof c.admin);check(!valid(c),"unterminated secret rejected");}
 {Outbox q;check(q.valid()&&q.count==0,"empty outbox valid");for(int i=0;i<16;i++)q.add(PUSH_ALARM,1700000000+i);check(q.count==16&&q.items[0].id==1&&q.items[15].id==16,"bounded ordered queue");check(!q.add(PUSH_TEST,0)&&q.lost==1,"overflow not silent");Outbox copy;memcpy(&copy,&q,sizeof q);check(copy.valid()&&copy.count==16&&copy.items[0].epoch==1700000000,"serialized snapshot restores backlog");q.pop();check(q.count==15&&q.items[0].id==2,"ordered remove after success");q.add(PUSH_ALARM,0);check(q.items[15].id==17,"unique sequence maintained");q.count=17;check(!q.valid(),"corrupt queue rejected");}
 check(acceptedResponse("{\"status\":1,\"request\":\"abc\"}"),"Pushover success");
 check(acceptedResponse("{ \"status\" : 1 }"),"Pushover whitespace");
 check(!acceptedResponse("{\"status\":0}"),"Pushover status 0 rejected");
 check(!acceptedResponse("{\"status\":10}"),"Pushover malformed success rejected");
 check(!acceptedResponse("{\"status\":1.1}"),"nonintegral status rejected");
 check(!acceptedResponse(""),"empty response rejected");
 int16_t samples[320];std::mt19937 gen(16);std::normal_distribution<float> n(0,200);
 for(int i=0;i<320;i++)samples[i]=int16_t(3000*sin(2*3.141592653589793*2350*i/16000)+n(gen));
 auto f=broad(samples,320);check(f.peakHz>=2300&&f.peakHz<=2400&&f.fraction>.5,"broad calibration detects unfamiliar 2350Hz");
 check(!analyse(samples,320,d.tone).match,"unrelated tone does not match configured 5075Hz");
 auto tone=ToneConfig{};tone.frequency=2350;check(analyse(samples,320,tone).match,"calibrated tone accepted");
 for(float hz: {2539.0f, 2450.0f, 2650.0f, 4880.0f, 5280.0f}){
  for(int i=0;i<320;i++)samples[i]=int16_t(1800*sin(2*3.141592653589793*hz*i/16000)+n(gen));
  check(analyse(samples,320,d.tone).match,"fundamental or harmonic within tolerance");
 }
 for(int i=0;i<320;i++)samples[i]=int16_t(2500*sin(2*3.141592653589793*2539*i/16000)+n(gen));
 auto nohalf=d.tone;nohalf.useHalfFrequency=false;check(!analyse(samples,320,nohalf).match,"optional fundamental disabled");
 {PulseGate g(d.tone);for(int i=0;i<25;i++)g.frame(true);for(int i=0;i<7;i++)check(!g.frame(false),"off debounce");check(g.frame(false),"short end of allowed pulse accepted");}
 {PulseGate g(d.tone);for(int i=0;i<24;i++)g.frame(true);for(int i=0;i<7;i++)g.frame(false);check(!g.frame(false),"too short pulse rejected");}
 {PulseGate g(d.tone);for(int i=0;i<86;i++)g.frame(true);for(int i=0;i<7;i++)g.frame(false);check(!g.frame(false),"overlong pulse rejected");}
 {PulseGate g(tone);for(int i=0;i<15;i++)g.frame(true);for(int i=0;i<2;i++)check(!g.frame(false),"pause qualification");check(g.frame(false)&&g.lastFrames==15,"pulse length diagnostic 300ms");}
 std::cout<<"TOTAL "<<passed<<" PASS\n";
}
