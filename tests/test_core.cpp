#include "../libs/firmware/HeizomatMonitor/AlarmCore.h"
#include <iostream>
#include <random>
#include <vector>
#include <stdexcept>
using namespace hm;
int passed=0;void check(bool b,const char* name){if(!b)throw std::runtime_error(name);++passed;std::cout<<"PASS "<<name<<"\n";}
int main(){
 {Alarm a;check(a.valid(),"default config");check(a.pulse(0)==NONE&&a.tick(60000)==NONE,"single pulse");}
 {Alarm a;for(int i=0;i<20;i++)a.pulse(i*2000);check(!a.isActive(),"20 pulses");}
 {Alarm a;Event e=NONE;for(int i=0;i<50;i++){a.tick(i*2000);e=a.pulse(i*2000);}check(e==ALARM,"50 pulses at 98 s");check(a.pulse(100000)==NONE,"no duplicate");check(a.tick(159999)==NONE&&a.tick(160000)==QUIET,"quiet after 60 s");}
 {Alarm a;Event e=NONE;for(int i=0;i<=30;i++){a.tick(i*10000);e=a.pulse(i*10000);}check(e==ALARM,"time alarm at 300 s");}
 {Alarm a;for(int i=0;i<50;i++){a.tick(i*20000);a.pulse(i*20000);}check(!a.isActive(),"20 s gaps reset");}
 {Alarm a;for(int i=0;i<25;i++)a.pulse(i*2000);for(int i=0;i<25;i++){a.tick(90000+i*2000);a.pulse(90000+i*2000);}check(!a.isActive(),"two bursts separated by long gap");}
 {Config c;c.useTime=false;Alarm a(c);for(int i=0;i<50;i++){a.tick(i*4000);a.pulse(i*4000);}check(!a.isActive(),"rolling window expires old pulses");}
 {Alarm a;for(int i=0;i<30;i++)a.pulse(i*10000);check(a.tick(300000)==NONE,"no time alarm without new pulse");}
 {Alarm a;for(int i=0;i<50;i++)a.pulse(i*2000);a.tick(158000);Event e=NONE;for(int i=0;i<50;i++)e=a.pulse(200000+i*2000);check(e==ALARM,"new incident after quiet");}
 {Config c;c.count=0;Alarm a(c);check(!a.valid()&&a.pulse(0)==NONE,"invalid settings blocked");}
 {Alarm a;for(int i=0;i<49;i++)a.pulse(i*2000);a.dataGap(98000);check(a.pulse(99000)==NONE,"missing audio resets candidate");}
 {Alarm a;for(int i=0;i<50;i++)a.pulse(i*2000);a.dataGap(157000);check(a.tick(158000)==NONE && a.tick(217000)==QUIET,"audio gap postpones quiet reset");}
 ToneConfig c;std::mt19937 rng(42);std::normal_distribution<float> noise(0,350);int16_t p[320];
 auto make=[&](float f,float amp){for(int i=0;i<320;i++)p[i]=(int16_t)(amp*sin(2*3.141592653589793*f*i/16000)+noise(rng));return analyse(p,320,c).match;};
 int good=0,bad=0,quiet=0;for(int k=0;k<200;k++){good+=make(3000,3000);bad+=make(1800,3000);quiet+=make(3000,0);}check(good==200,"synthetic target 200/200 frames");check(bad==0,"synthetic foreign tone 0/200");check(quiet==0,"synthetic noise 0/200");
 {PulseGate g(c);unsigned n=0;for(int j=0;j<50;j++){for(int i=0;i<20;i++)n+=g.frame(make(3000,3000));for(int i=0;i<80;i++)n+=g.frame(make(3000,0));}check(n==50,"audio frames -> exactly 50 pulses");}
 {PulseGate g(c);unsigned n=0;for(int i=0;i<140;i++)n+=g.frame(true);for(int i=0;i<4;i++)n+=g.frame(false);check(n==0,"continuous long tone rejected");}
 {PulseGate g(c);unsigned n=0;for(int i=0;i<3;i++)n+=g.frame(true);for(int i=0;i<4;i++)n+=g.frame(false);check(n==0,"short click rejected");}
 std::cout<<"TOTAL "<<passed<<" PASS\n";
}
