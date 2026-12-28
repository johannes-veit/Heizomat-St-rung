#include "WifiRecovery.h"
#include <cassert>
#include <cstdio>
using namespace hm;
int main(){
 using R=WifiRecovery;
 // Cold start, AP delayed, DHCP/IP not yet available.
 R a;
 assert(a.tick(0,false,true,true)==R::CONNECT);
 assert(a.tick(29999,false,true,true)==R::NONE);
 assert(a.tick(30000,false,true,true)==R::CONNECT);
 assert(a.tick(60000,false,true,true)==R::CONNECT);
 assert(a.tick(90000,false,true,true)==R::CONNECT);
 assert(a.tick(119999,false,true,true)==R::NONE);
 assert(a.tick(120000,false,true,false)==R::NONE); // in-flight send or OTA
 assert(a.tick(130000,false,true,true)==R::RESET_RADIO);
 assert(a.paused());
 assert(a.tick(130999,false,true,true)==R::NONE);
 assert(a.tick(131000,false,true,true)==R::RESUME_RADIO);
 assert(!a.paused());
 assert(a.tick(132000,true,true,true)==R::NONE);
 assert(a.tick(200000,true,true,true)==R::NONE); // No resets when connected
 assert(a.tick(200001,false,true,true)==R::CONNECT);
 assert(a.tick(201000,true,true,true)==R::NONE);
 // 24h outage: bounded retries continue forever, resume then succeed.
 R b;unsigned resets=0,resumes=0,connects=0;
 for(uint64_t t=0;t<=86400000;t+=1000){
  auto act=b.tick(t,false,true,true);
  if(act==R::RESET_RADIO)++resets;
  if(act==R::RESUME_RADIO)++resumes;
  if(act==R::CONNECT)++connects;
 }
 assert(resets>=700&&resets<=720&&resumes<=resets&&resets-resumes<=1&&connects>2000);
 if(b.paused())assert(b.tick(86402000,false,true,true)==R::RESUME_RADIO);
 assert(b.tick(86403000,true,true,true)==R::NONE);
 assert(b.tick(86404000,false,true,true)==R::CONNECT);
 R c;assert(c.tick(0,false,false,true)==R::NONE);
 assert(c.tick(86400000,false,false,true)==R::NONE);
 // Valid static network (documentation-only simulated subnet).
 FixedNetwork n{};strcpy(n.ssid,"example");
 n.ip={{192,0,2,45}};n.mask={{255,255,255,0}};
 n.gateway={{192,0,2,254}};n.dns1={{192,0,2,254}};
 assert(n.valid()&&n.matches("example")&&!n.matches("changed"));
 FixedNetwork invalid=n;invalid.ip={{192,0,2,0}};assert(!invalid.valid());
 invalid=n;invalid.ip={{192,0,2,255}};assert(!invalid.valid());
 invalid=n;invalid.gateway={{192,0,3,254}};assert(!invalid.valid());
 invalid=n;invalid.mask={{255,0,255,0}};assert(!invalid.valid());
 invalid=n;invalid.dns1={{0,0,0,0}};assert(!invalid.valid());
 invalid=n;invalid.magic=0;assert(!invalid.valid());
 invalid=n;memset(invalid.ssid,'A',sizeof invalid.ssid);assert(!invalid.valid());
 printf("PASS: cold start, 30s retries, 120s recovery, transfer guard, 24h outage, reconnect, static network validation (%u radio resets, %u resumes, %u attempts)\\n",resets,resumes,connects);
}
