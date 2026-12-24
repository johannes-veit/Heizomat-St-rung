#include "DeviceConfig.h"
#include <cassert>
#include <cstdio>
#include <type_traits>
using namespace hm;
int main(){
 static_assert(sizeof(DeviceConfig)==256,"config ABI");
 static_assert(LEGACY_QUEUE_SIZE==208,"legacy queue ABI");
 static_assert(std::is_trivially_copyable<Outbox>::value,"persisted binary");
 const uint32_t origin=1800000000;
 const uint32_t expected[]={5,10,15,45,75,105,135,165,195,225,285,345,405,465};
 Outbox q;uint32_t tm=origin+300;
 assert(q.startAlarm(tm));
 for(unsigned i=0;i<sizeof expected/sizeof expected[0];++i){
  assert(tm==origin+expected[i]*60);
  assert(q.count==1&&q.valid());uint32_t id=q.series.pendingId;
  assert(!q.queueSeries(tm)); // retries use the same queued job
  assert(!q.acceptSeries(id+1,tm));
  assert(q.acceptSeries(id,tm));q.pop();
  assert(q.series.accepted==i+1&&q.incidentActive&&q.valid());
  Outbox persisted=q;assert(persisted.valid());q=persisted;
  uint32_t wait=intervalSeconds(q.series.accepted);
  assert(q.series.remainingAfterBoot(tm)==wait);
  assert(q.series.remainingAfterBoot(tm+wait-1)==1);
  assert(q.series.remainingAfterBoot(tm+wait)==0);
  assert(q.series.remainingAfterBoot(tm-1)==wait);
  tm+=wait;assert(q.queueSeries(tm));
 }
 // Reset discards unsent reminders; an ACK from a previous incident cannot
 // advance the new one. Test/mic events do not advance the schedule.
 uint32_t old=q.series.pendingId;q.endAlarm();assert(q.pruneReminders(0));assert(q.count==0);
 assert(q.startAlarm(tm+300));assert(!q.acceptSeries(old,tm+301));assert(q.series.accepted==0);
 assert(q.acceptSeries(q.series.pendingId,tm+303));q.pop();assert(q.add(PUSH_TEST,tm+305));assert(!q.acceptSeries(q.items[0].id,tm+305));q.pop();
 q.endAlarm();assert(q.series.accepted==0&&q.valid());
 Outbox oldState;oldState.incidentActive=1;oldState.migrateLegacy();assert(oldState.valid()&&oldState.series.accepted==1);
 Outbox oldPending;oldPending.incidentActive=1;assert(oldPending.add(PUSH_ALARM,origin));oldPending.migrateLegacy();assert(oldPending.valid()&&oldPending.series.accepted==0&&oldPending.series.pendingId==oldPending.items[0].id);
 Outbox oldReminder;oldReminder.incidentActive=1;assert(oldReminder.add(PUSH_REMINDER,origin));oldReminder.migrateLegacy();assert(oldReminder.valid()&&oldReminder.series.accepted==1);
 // Even counter saturation never stops hourly reminders.
 PushSeries forever;forever.accepted=UINT32_MAX;forever.pendingId=1;
 assert(forever.acceptedJob(1,origin)&&forever.accepted==UINT32_MAX&&intervalSeconds(forever.accepted)==3600);
 printf("PASS: 14 exact timeline checkpoints, unbounded hourly phase, single pending job, reboot/clock handling, reset, stale ACK, legacy migration and counter saturation. Config %zu; legacy queue %zu; current queue %zu.\n",sizeof(DeviceConfig),LEGACY_QUEUE_SIZE,sizeof(Outbox));
}
