#include <cassert>
#include <cstdio>
#include "DeviceConfig.h"
int main(){hm::Outbox q;assert(q.valid());assert(q.startAlarm(123));assert(q.count==1);assert(q.startAlarm(124));assert(q.count==1);q.pop();assert(q.incidentActive);assert(q.add(hm::PUSH_REMINDER,125));assert(q.valid());assert(q.items[0].kind==hm::PUSH_REMINDER);q.endAlarm();assert(!q.incidentActive);q.pop();assert(q.valid());printf("PASS: alarm deduplication, reminder queue, reset; config size %zu, queue size %zu\n",sizeof(hm::DeviceConfig),sizeof(hm::Outbox));}
