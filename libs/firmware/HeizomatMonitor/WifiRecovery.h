#pragma once
#include <cstdint>
#include <cstring>
namespace hm {
struct IPv4 {
 uint8_t b[4]{};
 uint32_t value() const { return (uint32_t(b[0])<<24)|(uint32_t(b[1])<<16)|(uint32_t(b[2])<<8)|b[3]; }
 bool usable() const {return b[0]>0 && b[0]<224 && b[0]!=127 && value()!=0xffffffffu;}
};
struct FixedNetwork {
 uint32_t magic=0x484d4e01;
 char ssid[33]{};
 IPv4 ip{},mask{},gateway{},dns1{},dns2{};
 bool valid() const {
  if(magic!=0x484d4e01||!ssid[0]||!memchr(ssid,0,sizeof ssid))return false;
  uint32_t m=mask.value(), host=~m, a=ip.value(),g=gateway.value();
  if(!m||host<3||((host+1)&host)||!ip.usable()||!gateway.usable()||!dns1.usable())return false;
  if((a&m)!=(g&m)||a==g||!(a&host)||(a&host)==host||!(g&host)||(g&host)==host)return false;
  return !dns2.value()||dns2.usable();
 }
 bool matches(const char* wifi)const{return valid()&&strcmp(ssid,wifi)==0;}
};
// Monotonic, nonblocking station recovery. Wi-Fi actions belong to main task.
class WifiRecovery {
 public:
 enum Action {NONE, CONNECT, RESET_RADIO, RESUME_RADIO};
 static constexpr uint64_t RetryMs=30000, ResetMs=120000, OffMs=1000;
 private:
 bool offline=false, powering=false;
 uint64_t retryAt=0,resetAt=0,resumeAt=0;
 public:
 bool paused()const{return powering;}
 Action tick(uint64_t t,bool connected,bool configured,bool permitted){
  if(powering){
   if(t<resumeAt||!permitted)return NONE;
   powering=false;retryAt=t+RetryMs;resetAt=t+ResetMs;
   return RESUME_RADIO;
  }
  if(connected||!configured){offline=false;return NONE;}
  if(!offline){offline=true;retryAt=t;resetAt=t+ResetMs;}
  if(!permitted)return NONE;
  if(t>=resetAt){powering=true;resumeAt=t+OffMs;return RESET_RADIO;}
  if(t>=retryAt){retryAt=t+RetryMs;return CONNECT;}
  return NONE;
 }
};
}
