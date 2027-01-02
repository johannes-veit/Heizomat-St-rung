#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdio>
namespace hm {
constexpr uint32_t SC_MAGIC=0x48534301, SJ_MAGIC=0x48534A01;
constexpr uint64_t SC_HEARTBEAT_MS=60000, SC_MIN_MS=5000, SC_MAX_BACKOFF_MS=120000;
struct SymConfig {
 uint32_t magic=SC_MAGIC;
 char url[192]{}, secret[65]{};
 uint8_t enabled=0,reserved[2]{};
};
inline bool scHex(const char* x,size_t len) {
 if(!x)return false;
 for(size_t i=0;i<len;++i)if(!x[i])return false;
 if(x[len]!=0)return false;
 for(size_t i=0;i<len;++i)if(!((x[i]>='0'&&x[i]<='9')||(x[i]>='a'&&x[i]<='f')))return false;
 return true;
}
inline bool scURL(const char* url){
 // Only the official Connect hostname family and this exact read-only receiving hook.
 // No credentials, ports, IP-literals, query, redirects, or arbitrary local endpoints.
 const char* prefix="https://";const char* path="/hook/jvheizomat";
 if(!url||strncmp(url,prefix,8))return false;
 const char* host=url+8;const char* slash=strchr(host,'/');
 if(!slash||strcmp(slash,path))return false;
 size_t n=size_t(slash-host);const char* suffix=".ipmagic.de";size_t k=strlen(suffix);
 if(n<=k||n>253||strncmp(host+n-k,suffix,k))return false;
 size_t label=n-k;if(label>63||host[0]=='-'||host[label-1]=='-')return false;
 for(size_t i=0;i<label;++i)if(!((host[i]>='a'&&host[i]<='z')||(host[i]>='0'&&host[i]<='9')||host[i]=='-'))return false;
 return true;
}
inline bool scValid(const SymConfig& c){
 if(c.magic!=SC_MAGIC||c.enabled>1||!memchr(c.url,0,sizeof c.url)||!memchr(c.secret,0,sizeof c.secret))return false;
 if(c.url[0]&&!scURL(c.url))return false;
 if(c.secret[0]&&!scHex(c.secret,64))return false;
 return !c.enabled||(c.url[0]&&c.secret[0]);
}
// Keep the RC8 storage layout unchanged. A valid read may recover a
// transient NVS error, but may never silently replace a previously verified key.
static_assert(sizeof(SymConfig)==264,"RC8 NVS layout changed");
class SymConfigGuard {
 SymConfig trusted{};
 bool known=false;
 public:
 void remember(const SymConfig& c){trusted=c;known=true;}
 bool matches(const SymConfig& c)const{return known&&scValid(c)&&memcmp(&trusted,&c,sizeof c)==0;}
 bool verify(const SymConfig& read,SymConfig& active){
  if(!scValid(read)||(known&&memcmp(&trusted,&read,sizeof read)!=0))return false;
  remember(read);active=read;return true;
 }
};
// Copy/paste provisioning, identical to the module-generated code. Never sent via Pushover.
inline bool scPairing(const char* code,SymConfig& out){
 if(!code||strncmp(code,"JVH1|",5))return false;
 const char* url=code+5;const char* sep=strchr(url,'|');
 if(!sep||sep==url||size_t(sep-url)>=sizeof out.url||!scHex(sep+1,64))return false;
 SymConfig c{};memcpy(c.url,url,size_t(sep-url));memcpy(c.secret,sep+1,64);c.enabled=1;
 if(!scValid(c))return false;
 out=c;return true;
}
// A watchdog reboot must not create a reboot loop while the microphone
// qualifies an alarm. The pause marker also works when NTP is not yet valid.
constexpr uint32_t NET_QUARANTINE_SEC=900;
inline bool scPauseActive(uint32_t until,uint32_t now,uint64_t uptime){
 if(!until||uptime>=uint64_t(NET_QUARANTINE_SEC)*1000)return false;
 return until==1||!now||now<until;
}
inline uint32_t netPauseDeadline(uint32_t now){
 return now&&now<=UINT32_MAX-NET_QUARANTINE_SEC?now+NET_QUARANTINE_SEC:1;
}
struct SymJournal {
 uint32_t magic=SJ_MAGIC, count=0,lastAlarm=0;
 bool valid()const{return magic==SJ_MAGIC;}
 void alarm(uint32_t t){if(count!=UINT32_MAX)++count;lastAlarm=t;}
};
struct SymState {
 // Independent, compact snapshot of the actual alarm (not Pushover delivery).
 uint32_t alarms=0,lastAlarm=0,accepted=0;
 uint8_t armed=0,alarm=0,candidate=0,audio=0,storage=0,pushOK=0,journalOK=0;
 bool operator==(const SymState& x)const{
  return alarms==x.alarms&&lastAlarm==x.lastAlarm&&accepted==x.accepted&&armed==x.armed&&alarm==x.alarm&&candidate==x.candidate&&audio==x.audio&&storage==x.storage&&pushOK==x.pushOK&&journalOK==x.journalOK;
 }
 bool operator!=(const SymState& x)const{return !(*this==x);}
};
struct SymFrame {
 SymState state{};
 uint32_t epoch=0,seq=0;
 char boot[17]{};
};
inline bool scPayload(const SymFrame& f,const char* version,char* out,size_t cap){
 if(!f.seq||!f.epoch||!memchr(f.boot,0,sizeof f.boot)||!scHex(f.boot,16))return false;
 int n=snprintf(out,cap,
 "{\"v\":1,\"device\":\"heizomat\",\"fw\":\"%s\",\"boot\":\"%s\",\"seq\":%lu,\"ts\":%lu,\"armed\":%u,\"alarm\":%u,\"candidate\":%u,\"audio\":%u,\"storage\":%u,\"push_ok\":%u,\"journal_ok\":%u,\"alarms\":%lu,\"last_alarm\":%lu,\"push_count\":%lu}",
 version,f.boot,(unsigned long)f.seq,(unsigned long)f.epoch,unsigned(f.state.armed),unsigned(f.state.alarm),unsigned(f.state.candidate),unsigned(f.state.audio),unsigned(f.state.storage),unsigned(f.state.pushOK),unsigned(f.state.journalOK),(unsigned long)f.state.alarms,(unsigned long)f.state.lastAlarm,(unsigned long)f.state.accepted);
 return n>0&&size_t(n)<cap;
}
class SymSchedule {
 uint64_t sentAt=0,next=0,lastOK=0,delay=10000,blockedUntil=0;
 bool attempted=false,ok=false,hasSent=false;
 SymState sent{},seen{};
 public:
 bool due(uint64_t now,const SymState& s,bool available){
  if(!available||now<blockedUntil)return false;
  if(attempted&&now-sentAt<SC_MIN_MS)return false;
  // State change is coalesced and sent at most once per 5s, including during backoff.
  if(!hasSent||s!=seen)return true;
  return now>=next;
 }
 void start(uint64_t now,const SymState& s){sentAt=now;attempted=true;hasSent=true;sent=seen=s;next=now+SC_HEARTBEAT_MS;}
 void finish(uint64_t now,bool accepted,uint32_t retrySec=0){
  if(accepted){ok=true;lastOK=now;delay=10000;next=now+SC_HEARTBEAT_MS;blockedUntil=0;}
  else{next=now+delay;delay=delay>=SC_MAX_BACKOFF_MS/2?SC_MAX_BACKOFF_MS:delay*2;if(retrySec){blockedUntil=now+uint64_t(retrySec)*1000;if(next<blockedUntil)next=blockedUntil;}}
 }
 // The shared TLS worker gives a due heartbeat a bounded slot even
 // when the Pushover outbox has many notices. Never bypass server backoff.
 bool overdueSlot(uint64_t now,const SymState& s,bool available){
  return due(now,s,available)&&(!attempted||now-sentAt>=90000);
 }
 uint64_t waitMs(uint64_t now)const{uint64_t at=next>blockedUntil?next:blockedUntil;return at>now?at-now:0;}
 bool stale(uint64_t now)const{return !ok||now-lastOK>=180000;}
 uint64_t age(uint64_t now)const{return ok?now-lastOK:UINT64_MAX;}
 void reconnect(uint64_t now){if(next>now+SC_MIN_MS)next=now+SC_MIN_MS;}
};
}
