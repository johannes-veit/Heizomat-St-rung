#pragma once
#include <cstdint>
namespace hm {
struct LedColor {
 uint8_t r,g,b;
 bool operator==(const LedColor& x)const{return r==x.r&&g==x.g&&b==x.b;}
};
enum class LedState:uint8_t {Boot,Normal,Disconnected,Alarm,AlarmDisconnected,Technical,TechnicalDisconnected,Unarmed,Suspect};
inline LedState ledState(bool starting,bool armed,bool alarm,bool online,bool technical,bool suspect){
 if(alarm&&armed)return online?LedState::Alarm:LedState::AlarmDisconnected;
 if(starting)return LedState::Boot;
 if(technical)return online?LedState::Technical:LedState::TechnicalDisconnected;
 if(!online)return LedState::Disconnected;
 if(!armed)return LedState::Unarmed;
 if(suspect)return LedState::Suspect;
 return LedState::Normal;
}
// A stalled main task must not leave the previous green indication
// latched. Preserve any confirmed alarm even while reporting is impaired.
inline LedState supervisedLed(LedState desired,bool stale,bool newAlarm){
 if(stale){
  if(newAlarm||desired==LedState::Alarm||desired==LedState::AlarmDisconnected)return LedState::AlarmDisconnected;
  return LedState::TechnicalDisconnected;
 }
 if(newAlarm&&(desired!=LedState::Alarm&&desired!=LedState::AlarmDisconnected))return LedState::AlarmDisconnected;
 return desired;
}
inline const char* ledName(LedState s){
 switch(s){
  case LedState::Boot:return "Start/Update (gelb)";
  case LedState::Normal:return "Betrieb (gruen)";
  case LedState::Disconnected:return "Verbindung unterbrochen (gelb)";
  case LedState::Alarm:return "Heizomat-Stoerung (rot pulsierend)";
  case LedState::AlarmDisconnected:return "Heizomat-Stoerung und Verbindung unterbrochen (rot/gelb)";
  case LedState::Technical:return "Technische Stoerung (rot blinkend)";
  case LedState::TechnicalDisconnected:return "Technische Stoerung und Verbindung unterbrochen (rot/gelb)";
  case LedState::Unarmed:return "Unscharf (blau)";
  default:return "Alarmpruefung (gelb pulsierend)";
 }
}
inline LedColor ledColor(LedState s,uint64_t t){
 constexpr LedColor yellow{38,24,0};
 uint32_t phase=uint32_t(t%1600);
 if(phase>800)phase=1600-phase;
 const uint8_t red=uint8_t(9+phase*47/800);
 switch(s){
  case LedState::Normal:return {0,34,0};
  case LedState::Boot:case LedState::Disconnected:return yellow;
  case LedState::Unarmed:return {0,0,30};
  case LedState::Suspect:return {uint8_t(12+phase*26/800),uint8_t(8+phase*16/800),0};
  case LedState::Alarm:return {red,0,0};
  case LedState::AlarmDisconnected:return t%3200<1600?LedColor{red,0,0}:yellow;
  case LedState::Technical:return t%800<400?LedColor{52,0,0}:LedColor{7,0,0};
  case LedState::TechnicalDisconnected:return t%1600<800?LedColor{52,0,0}:yellow;
 }
 return yellow;
}
}
