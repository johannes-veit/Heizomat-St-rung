#include "../libs/firmware/HeizomatMonitor/DeviceConfig.h"
#include "../libs/firmware/HeizomatMonitor/UpdateSafety.h"
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>
#include <cstring>
using namespace hm;
int main(){
 unsigned allowed=0;
 for(unsigned bits=0;bits<512;++bits){
  UpdateReadiness s;
  s.armed=bits&1;s.audioLive=bits&2;s.alarm=bits&4;s.qualifying=bits&8;
  s.storageOK=bits&16;s.tasksReady=bits&32;s.calibrating=bits&64;s.busy=bits&128;s.restarting=bits&256;
  bool expect=(bits&~1u)==(2|16|32);
  assert(updateAllowed(s)==expect);allowed+=expect;
 }
 assert(allowed==2);
 std::mt19937 rng(20261223);
 for(unsigned test=0;test<1000;++test){
  std::vector<uint8_t> bytes(1024+rng()%10000);
  for(auto& b:bytes)b=uint8_t(rng());
  size_t at=rng()%(bytes.size()-sizeof APP_ID);
  memcpy(bytes.data()+at,APP_ID,sizeof APP_ID-1);
  ImageTransfer image;assert(image.begin(bytes.size()));
  size_t offset=0;
  while(offset<bytes.size()){
   size_t n=std::min(bytes.size()-offset,size_t(1+rng()%300));
   assert(image.append(bytes.data()+offset,n));offset+=n;
   if(offset<bytes.size())assert(!image.complete());
  }
  assert(image.complete());image.abort();assert(!image.complete());
  assert(image.begin(bytes.size()));assert(image.append(bytes.data(),bytes.size()-1));assert(!image.complete());
  assert(image.begin(bytes.size()-1));assert(!image.append(bytes.data(),bytes.size()));assert(!image.complete());
  std::fill(bytes.begin(),bytes.end(),0x41);
  assert(image.begin(bytes.size()));assert(image.append(bytes.data(),bytes.size()));assert(!image.complete());
 }
 ImageTransfer invalid;assert(!invalid.begin(0));assert(!invalid.begin(MAX_APP_SIZE+1));assert(!invalid.begin(2048,1024));
 // 30 days of continuous alarm with power cycles, delayed API, and a 24h outage.
 // A failed send is the same retained job; next interval begins after acceptance.
 Outbox q;uint32_t t=1800000300,start=t;
 assert(q.startAlarm(t));
 unsigned accepted=0;bool outage=false;
 while(t-start<30u*86400){
  assert(q.count==1&&q.valid());
  uint32_t id=q.series.pendingId;
  if(accepted==20&&!outage){
   outage=true;
   // Hours of failed retries don't advance the series or duplicate notices.
   for(unsigned attempt=0;attempt<96;++attempt){t+=900;assert(!q.queueSeries(t));assert(q.count==1&&q.series.pendingId==id&&q.series.accepted==accepted);Outbox reboot=q;q=reboot;assert(q.valid());}
  }
  assert(q.acceptSeries(id,t));q.pop();++accepted;
  uint32_t interval=intervalSeconds(q.series.accepted);
  assert(interval==(accepted<3?300:accepted<10?1800:3600));
  Outbox persisted=q;q=persisted;
  assert(q.valid()&&q.series.remainingAfterBoot(t+interval-1)==1);
  t+=interval;assert(q.queueSeries(t));
 }
 assert(accepted>650&&accepted<725);
 uint32_t old=q.series.pendingId;q.endAlarm();q.pruneReminders(0);assert(q.count==0);
 assert(q.startAlarm(t+300));assert(!q.acceptSeries(old,t+300));
 // Queue-full scenario: no silent reclassification, retry once a slot opens.
 Outbox full;for(unsigned i=0;i<16;++i)assert(full.add(PUSH_ALARM,t));
 assert(!full.startAlarm(t));assert(full.incidentActive&&!full.series.pendingId&&full.valid());
 full.pop();assert(full.queueSeries(t));assert(full.valid()&&full.count==16);
 // NVS compatibility at byte level, with the old prefix only.
 Outbox legacy;legacy.incidentActive=1;assert(legacy.add(PUSH_ALARM,t));
 Outbox migrated; std::memcpy(reinterpret_cast<unsigned char*>(&migrated),reinterpret_cast<const unsigned char*>(&legacy),LEGACY_QUEUE_SIZE);
 assert(migrated.valid());migrated.migrateLegacy();assert(migrated.valid()&&migrated.series.pendingId==migrated.items[0].id);
 printf("PASS: 512 OTA guard combinations; 1000 randomized upload/chunk, truncation, overrun and wrong-image cases; 30-day simulated alarm, %u accepted pushes, 24h outage with 96 retries/reboots; queue reserve, stale ACK, byte-level NVS migration.\n",accepted);
}
