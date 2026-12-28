#include "LedStatus.h"
#include <cassert>
#include <cstdio>
using namespace hm;
int main(){
 assert(ledState(true,true,false,false,true,false)==LedState::Boot);
 assert(ledState(false,true,false,true,false,false)==LedState::Normal);
 assert(ledState(false,true,false,false,false,false)==LedState::Disconnected);
 assert(ledState(false,true,true,true,false,false)==LedState::Alarm);
 assert(ledState(false,true,true,false,true,false)==LedState::AlarmDisconnected);
 assert(ledState(false,true,false,true,true,false)==LedState::Technical);
 assert(ledState(false,true,false,false,true,false)==LedState::TechnicalDisconnected);
 assert(ledState(false,false,false,true,false,false)==LedState::Unarmed);
 assert(ledState(false,true,false,true,false,true)==LedState::Suspect);
 for(int i=0;i<=8;++i)for(uint64_t t=0;t<6400;t+=80){
  auto c=ledColor(static_cast<LedState>(i),t);assert(c.r||c.g||c.b);
 }
 auto c=ledColor(LedState::AlarmDisconnected,0);assert(c.r&&!c.g);
 c=ledColor(LedState::AlarmDisconnected,1600);assert(c.r&&c.g);
 assert(ledColor(LedState::Alarm,800).r>ledColor(LedState::Alarm,0).r);
 puts("PASS: RGB status priorities, simultaneous alarm + network loss, never dark in running states");
}
