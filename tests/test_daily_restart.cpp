#include "DailyRestart.h"
#include <cassert>
#include <cstdio>
using namespace hm;
int main(){
 // Fixed UTC timestamps (timezone independent). 2027-01-02 04:30Z = 05:30 CET.
 assert(berlinTime(1798864200).day==20270102);
 auto a=berlinTime(1798864200);assert(a.hour==5&&a.minute==30&&dailyWindow(a,0));
 assert(!dailyWindow(berlinTime(1798864199),0));assert(!dailyWindow(berlinTime(1798864260),0));
 assert(!dailyWindow(a,1798864200));assert(!dailyWindow(a,1798950600));assert(!dailyWindow(a,UINT32_MAX));
 assert(dailyWindow(berlinTime(1798950600),1798864200));
 // DST boundaries 2027-03-28 and 2027-10-31, checked separately below.
 auto t=berlinTime(1806195599);assert(t.day==20270328&&t.hour==1&&t.minute==59);
 t=berlinTime(1806195600);assert(t.hour==3&&t.minute==0);
 t=berlinTime(1824944399);assert(t.day==20271031&&t.hour==2&&t.minute==59);
 t=berlinTime(1824944400);assert(t.hour==2&&t.minute==0);
 DailyInputs in{true,true,true,true,true,true,true,true,true,DailyMinUptimeMs,DailyQuietMs};
 assert(dailyReady(in));auto x=in;x.armed=false;assert(!dailyReady(x));x=in;x.clockFresh=false;assert(!dailyReady(x));
 x=in;x.quiet=false;assert(!dailyReady(x));x=in;x.healthy=false;assert(!dailyReady(x));
 x=in;x.network=false;assert(!dailyReady(x));x=in;x.symConfirmed=false;assert(!dailyReady(x));
 x=in;x.storage=false;assert(!dailyReady(x));x=in;x.workersIdle=false;assert(!dailyReady(x));
 x=in;x.serviceIdle=false;assert(!dailyReady(x));x=in;x.uptime--;assert(!dailyReady(x));
 x=in;x.quietAge--;assert(!dailyReady(x));
 PlannedMicGate g;auto m=g.update(5000,true,true,false);assert(!m.fault&&!m.recovered);
 m=g.update(12000,true,false,true);assert(!m.fault&&!m.recovered);
 m=g.update(30000,true,false,false);assert(!m.fault&&!m.recovered);
 PlannedMicGate bad;m=bad.update(5000,true,true,false);assert(!m.fault);
 m=bad.update(30000,true,false,false);assert(m.fault&&!m.recovered);
 m=bad.update(40000,true,false,true);assert(m.recovered);
 PlannedMicGate ordinary;m=ordinary.update(5000,false,true,false);assert(m.fault);
 puts("PASS daily restart CET/CEST, all safeguards, no catch-up/repeat, startup mic grace");
}
