#include "StatusView.h"
#include <cassert>
#include <cstring>
#include <cstdio>
int main() {
 using namespace hm;
 unsigned checked=0;
 for(unsigned i=0;i<64;i++){
  PanelInput p; p.armed=i&1;p.alarm=i&2;p.qualifying=i&4;p.audioLive=i&8;p.servicesReady=i&16;p.restarting=i&32;
  auto v=panelView(p);
  assert((!strcmp(v.color,"green"))==(p.armed&&!p.alarm&&!p.qualifying&&p.audioLive&&p.servicesReady&&!p.restarting));
  assert((!strcmp(v.color,"red"))==(p.armed&&p.alarm));
  if(!p.armed)assert(panelState(p)==PanelState::Unarmed);
  ++checked;
 }
 PanelInput p; p.armed=p.audioLive=p.servicesReady=true;
 assert(panelState(p)==PanelState::Clear);
 p.qualifying=true;assert(panelState(p)==PanelState::Suspect);
 p.alarm=true;assert(panelState(p)==PanelState::Alarm);
 p.audioLive=false;assert(panelState(p)==PanelState::Alarm);
 p.alarm=p.qualifying=false;assert(panelState(p)==PanelState::Unavailable);
 p.audioLive=true;assert(panelState(p)==PanelState::Clear);
 std::printf("PASS: %u status combinations and alarm/reset transition cases\n",checked);
}
