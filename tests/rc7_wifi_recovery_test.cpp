#include "WifiRecovery.h"
#include "SymconCore.h"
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
 assert(resets==96&&resumes<=resets&&resets-resumes<=1&&connects>2000);
 if(b.paused())assert(b.tick(86402000,false,true,true)==R::RESUME_RADIO);
 assert(b.tick(86403000,true,true,true)==R::NONE);
 assert(b.tick(86404000,false,true,true)==R::CONNECT);
 R c;assert(c.tick(0,false,false,true)==R::NONE);
 assert(c.tick(86400000,false,false,true)==R::NONE);
 // Connected, but repeated HTTPS transport failures or no NTP. Never
 // reset on HTTP errors or short transients, and limit opportunistic repairs.
 TransportRecovery tr;tr.link(1000,true);
 tr.result(1000,-1);tr.result(61000,-1);tr.result(121000,-5);
 assert(!tr.due(180999,true));assert(tr.due(181000,true));
 tr.result(181001,403);assert(!tr.due(181002,true));
 tr.result(200000,-1001);assert(tr.errors()==0);
 tr.result(210000,-1);tr.result(270000,-1);tr.result(390000,-11);
 assert(tr.due(390000,true));
 R force;assert(force.tick(390000,true,true,false,true)==R::NONE);
 assert(force.tick(390001,true,true,true,true)==R::RESET_RADIO);
 assert(force.tick(390500,true,true,true,true)==R::NONE);
 tr.repaired(390001);tr.link(390002,false);tr.link(391001,true);
 assert(force.tick(391001,false,true,true)==R::RESUME_RADIO);
 assert(force.tick(391002,true,true,true,true)==R::NONE);
 assert(force.tick(1290000,true,true,true,true)==R::NONE);
 assert(force.tick(1290001,true,true,true,true)==R::RESET_RADIO);
 tr.result(400000,-1);tr.result(500000,-1);tr.result(600000,-1);
 assert(!tr.due(700000,true));assert(tr.due(1290001,true));
 TransportRecovery clock;clock.link(1,true);
 assert(!clock.due(300000,false));assert(clock.due(300001,false));
 assert(!clock.due(300001,true));
 // Association without an address must not be interrupted at 30s.
 R dhcp;assert(dhcp.tick(0,false,true,true)==R::CONNECT);
 assert(dhcp.tick(30000,false,true,true,false,true)==R::NONE);
 assert(dhcp.tick(60000,false,true,true,false,true)==R::NONE);
 assert(dhcp.tick(90000,false,true,true,false,true)==R::NONE);
 assert(dhcp.tick(119999,false,true,true,false,true)==R::NONE);
 assert(dhcp.tick(120000,false,true,true,false,true)==R::RESET_RADIO);
 assert(dhcp.tick(121000,false,true,true)==R::RESUME_RADIO);
 assert(dhcp.tick(151000,false,true,true,false,true)==R::NONE);
 assert(dhcp.tick(241000,false,true,true,false,true)==R::CONNECT); // cooldown: targeted retry
 assert(dhcp.tick(271000,false,true,true,false,true)==R::NONE);
 assert(dhcp.tick(280000,true,true,true)==R::NONE);
 // NVS transient corruption: never rotate the existing coupling secret,
 // recover verified data automatically, reject a different valid key.
 SymConfig original{},active{};
 assert(scPairing("JVH1|https://example.ipmagic.de/hook/jvheizomat|0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",original));
 SymConfigGuard guard;assert(guard.verify(original,active));assert(guard.matches(active));
 SymConfig damaged=original;damaged.magic=0;
 assert(!guard.verify(damaged,active)&&guard.matches(active));
 damaged=original;damaged.secret[0]='a';assert(scValid(damaged));
 assert(!guard.verify(damaged,active)&&guard.matches(active));
 active.secret[0]='a';assert(!guard.matches(active));
 assert(guard.verify(original,active)&&guard.matches(active));
 SymFrame frame{};char payload[512];
 frame.epoch=1700000000;frame.seq=1;strcpy(frame.boot,"0123456789abcdef");
 assert(scPayload(frame,"0.2.5-RC9",payload,sizeof payload));
 memset(frame.boot,'a',sizeof frame.boot);
 assert(!scPayload(frame,"0.2.5-RC9",payload,sizeof payload));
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
 printf("PASS: cold start, 30s retries, 120s recovery, transfer guard, 24h outage, reconnect, transport and static network validation (%u radio resets, %u resumes, %u attempts)\n",resets,resumes,connects);
}

