#pragma once
#include "AlarmCore.h"
#include "PushSchedule.h"
#include <cstddef>
#include <cstring>
#include <cstdint>
#include <cctype>
namespace hm {
constexpr uint32_t CFG_MAGIC=0x484D0202;
struct DeviceConfig {
 uint32_t magic=CFG_MAGIC;
 char ssid[33]{}, wifi[65]{}, token[31]{}, user[31]{};
 char admin[25]{};
 // Startwerte aus dem originalen Heizomat-Stoervideo vom 21.12.2026.
 ToneConfig tone = []{ToneConfig t; t.frequency=5075; t.tolerance=250; t.minRms=180;
  t.minFraction=.30f; t.minFrames=25; t.maxFrames=85; t.offFrames=8; t.useHalfFrequency=true; return t;}();
 Config alarm = []{Config c; c.useCount=false; c.minInterval=1000; c.maxGap=6000; return c;}();
 uint8_t armed=0, confirmPin=0, reserved[2]{};
};
inline bool keyValid(const char* x) {
 if(!x||strlen(x)!=30)return false;
 for(const char* p=x;*p;++p)if(!((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')))return false;
 return true;
}
inline bool bounded(const char* p,size_t n){return memchr(p,0,n)!=nullptr;}
inline bool valid(const DeviceConfig& c){
 if(c.magic!=CFG_MAGIC||!bounded(c.ssid,sizeof c.ssid)||!bounded(c.wifi,sizeof c.wifi)||!bounded(c.user,sizeof c.user)||!bounded(c.token,sizeof c.token)||!bounded(c.admin,sizeof c.admin))return false;
 if(c.armed>1||c.confirmPin>1||strlen(c.admin)<12||!validTone(c.tone)||!Alarm(c.alarm).valid())return false;
 if((c.user[0]&&!keyValid(c.user))||(c.token[0]&&!keyValid(c.token)))return false;
 if(c.alarm.duration<1000||c.alarm.duration>3600000||c.alarm.window<1000||c.alarm.window>3600000||c.alarm.maxGap<1000||c.alarm.maxGap>180000||c.alarm.clear>3600000)return false;
 if(c.armed&&(!c.confirmPin||!c.ssid[0]||!keyValid(c.user)||!keyValid(c.token)))return false;
 return true;
}
// Bounded JSON syntax checker; accepts only a single top-level integer status:1.
// Do not confuse an error string, a nested status, or a truncated body with success.
class ResponseParser {
 const char* p;
 void ws(){while(*p&&std::isspace(static_cast<unsigned char>(*p)))++p;}
 bool take(char c){ws();if(*p!=c)return false;++p;return true;}
 bool string(bool* isStatus=nullptr){
  ws();if(*p!='"')return false;++p;const char* start=p;bool escaped=false;
  while(*p&&*p!='"'){
   if(static_cast<unsigned char>(*p)<32)return false;
   if(*p=='\\'){
    escaped=true;++p;
    if(!*p)return false;
    if(*p=='u'){for(int i=0;i<4;i++){++p;if(!*p||!std::isxdigit(static_cast<unsigned char>(*p)))return false;}}
    else if(!strchr("\"\\/bfnrt",*p))return false;
   }
   ++p;
  }
  if(*p!='"')return false;
  if(isStatus){if(escaped)return false;*isStatus=p-start==6&&!memcmp(start,"status",6);}
  ++p;return true;
 }
 bool number(){
  ws();if(*p=='-')++p;
  if(*p=='0')++p;
  else if(*p>='1'&&*p<='9'){do{++p;}while(*p>='0'&&*p<='9');}
  else return false;
  if(*p=='.'){++p;if(*p<'0'||*p>'9')return false;while(*p>='0'&&*p<='9')++p;}
  if(*p=='e'||*p=='E'){++p;if(*p=='+'||*p=='-')++p;if(*p<'0'||*p>'9')return false;while(*p>='0'&&*p<='9')++p;}
  return true;
 }
 bool value(unsigned depth){
  if(depth>8)return false;
  ws(); if(*p=='"')return string();
  if(*p=='{'||*p=='['){bool obj=*p++=='{';char close=obj?'}':']';if(take(close))return true;
   do{if(obj&&(!string()||!take(':')))return false;if(!value(depth+1))return false;}while(take(','));
   return take(close);
  }
  for(const char* x: {"true","false","null"}){size_t n=strlen(x);if(!strncmp(p,x,n)){p+=n;return true;}}
  return number();
 }
 public:
 explicit ResponseParser(const char* s):p(s){}
 bool parse(){
  if(!take('{'))return false;
  bool seen=false,accepted=false;
  do{bool status=false;if(!string(&status)||!take(':'))return false;ws();
   if(status){if(seen)return false;seen=true;const char* start=p;if(!number())return false;accepted=p-start==1&&*start=='1';}
   else if(!value(1))return false;
  }while(take(','));
  if(!take('}'))return false;
  ws();return seen&&accepted&&!*p;
 }
};
inline bool acceptedResponse(const char* body){
 if(!body||strlen(body)>2048)return false;
 return ResponseParser(body).parse();
}
enum Kind:uint8_t { PUSH_ALARM=1,PUSH_MIC_FAULT=2,PUSH_MIC_RECOVERY=3,PUSH_TEST=4,LOCAL_QUIET=5,PUSH_REMINDER=6 };
struct Notice { uint32_t id=0, epoch=0; Kind kind=PUSH_ALARM; uint8_t bootDelayed=0; uint8_t pad[2]{}; };
struct Outbox {
 uint32_t magic=0x484D5101,next=1,lost=0; uint8_t count=0,incidentActive=0,micFaultActive=0; uint8_t pad[1]{};
 Notice items[16]{};
 PushSeries series{}; // appended; original 208-byte queue prefix unchanged
 bool valid()const{
  if(magic!=0x484D5101||count>16||next==0||incidentActive>1||micFaultActive>1)return false;
  for(unsigned i=0;i<count;++i){
   if(items[i].id==0||items[i].kind<PUSH_ALARM||(items[i].kind>PUSH_TEST&&items[i].kind!=PUSH_REMINDER)||items[i].bootDelayed>1)return false;
   for(unsigned j=0;j<i;++j)if(items[j].id==items[i].id)return false;
  }
  if(!incidentActive&&(series.accepted||series.pendingId||series.lastAcceptedEpoch))return false;
  if(series.pendingId){bool found=false;for(unsigned i=0;i<count;++i)if(items[i].id==series.pendingId&&(items[i].kind==(series.accepted?PUSH_REMINDER:PUSH_ALARM)))found=true;if(!found)return false;}
  return true;
 }
 void lose(uint32_t n=1){lost=UINT32_MAX-lost<n?UINT32_MAX:lost+n;}
 bool add(Kind k,uint32_t epoch) {
  if(k<PUSH_ALARM||(k>PUSH_TEST&&k!=PUSH_REMINDER))return false;
  // Leave four slots for real alarms. Never replace head (may be in flight).
  if(k!=PUSH_ALARM&&count>=12){lose();return false;}
  if(count>=16){
   unsigned i=1;while(i<count&&items[i].kind==PUSH_ALARM)++i;
   if(i==count){lose();return false;}
   removeAt(i);lose();
  }
  // With a 16-entry queue a free nonzero ID always exists, even after wrap.
  bool used;do{used=false;for(unsigned i=0;i<count;++i)if(items[i].id==next)used=true;if(used&&++next==0)next=1;}while(used);
  Notice n; n.id=next++;if(!next)next=1;n.epoch=epoch;n.kind=k;items[count++]=n;return true;
 }
 bool queueSeries(uint32_t tm){
  if(!incidentActive||series.pendingId)return false;
  if(!add(series.accepted?PUSH_REMINDER:PUSH_ALARM,tm))return false;
  series.pendingId=items[count-1].id;return true;
 }
 bool startAlarm(uint32_t tm){if(incidentActive)return true;incidentActive=1;series.reset();return queueSeries(tm);}
 void endAlarm(){incidentActive=0;series.reset();}
 bool acceptSeries(uint32_t id,uint32_t tm){return incidentActive&&series.acceptedJob(id,tm);}
 // Keep only the current reminder. A job already on the wire cannot be recalled.
 bool pruneReminders(uint32_t inFlight){
  bool changed=false;for(unsigned i=0;i<count;){
   if(items[i].kind==PUSH_REMINDER&&items[i].id!=inFlight&&(!incidentActive||items[i].id!=series.pendingId)){removeAt(i);changed=true;}
   else ++i;
  }return changed;
 }
 void migrateLegacy(){
  series.reset();if(!incidentActive)return;
  // Old firmware did not record delivered push counts. Treat the newest
  // pending alarm/reminder as current; otherwise assume initial alert delivered.
  series.accepted=1;
  for(unsigned i=count;i>0;--i){
   const Notice& n=items[i-1];
   if(n.kind==PUSH_ALARM||n.kind==PUSH_REMINDER){series.accepted=n.kind==PUSH_ALARM?0:1;series.pendingId=n.id;break;}
  }
 }
 bool startMicFault(uint32_t tm){if(micFaultActive)return true;micFaultActive=1;return add(PUSH_MIC_FAULT,tm);}
 bool endMicFault(uint32_t tm){if(!micFaultActive)return true;micFaultActive=0;return add(PUSH_MIC_RECOVERY,tm);}
 void removeAt(unsigned i){if(i>=count)return;if(items[i].id==series.pendingId)series.pendingId=0;for(unsigned j=i+1;j<count;++j)items[j-1]=items[j];items[--count]={};}
 // Promote the current real alarm, then an older real alarm, ahead of
 // test/fault/reminder traffic. Never reorder an in-flight head.
 bool promoteAlarm(uint32_t inFlight){
  if(inFlight||count<2)return false;
  unsigned pick=count;
  if(incidentActive&&!series.accepted&&series.pendingId){
   for(unsigned i=0;i<count;++i)if(items[i].id==series.pendingId&&items[i].kind==PUSH_ALARM){pick=i;break;}
  }
  if(pick==count)for(unsigned i=0;i<count;++i)if(items[i].kind==PUSH_ALARM){pick=i;break;}
  if(pick==count||pick==0)return false;
  Notice n=items[pick];for(unsigned i=pick;i>0;--i)items[i]=items[i-1];items[0]=n;return true;
 }
 bool isCurrentFirstAlarm(const Notice& n)const{return incidentActive&&!series.accepted&&series.pendingId==n.id&&n.kind==PUSH_ALARM;}
 void pop(){removeAt(0);}
};
constexpr size_t LEGACY_QUEUE_SIZE=offsetof(Outbox,series);
static_assert(LEGACY_QUEUE_SIZE==208,"Old NVS queue prefix changed");
static_assert(sizeof(DeviceConfig)==256,"NVS config layout changed");
}
