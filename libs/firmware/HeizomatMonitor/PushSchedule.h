#pragma once
#include <cstdint>
namespace hm {
// Number of acknowledged alarm notifications in the current incident.
// Time is monotonic while running; epoch is only used to restore after reboot.
inline uint32_t intervalSeconds(uint32_t accepted) {
 return accepted==0?0:accepted<3?300:accepted<10?1800:3600;
}
struct PushSeries {
 uint32_t accepted=0, pendingId=0, lastAcceptedEpoch=0;
 void reset(){*this=PushSeries{};}
 bool acceptedJob(uint32_t id,uint32_t epoch) {
  if(!id||pendingId!=id)return false;
  if(accepted!=UINT32_MAX)++accepted;
  pendingId=0;lastAcceptedEpoch=epoch;return true;
 }
 uint32_t remainingAfterBoot(uint32_t nowEpoch)const {
  uint32_t wait=intervalSeconds(accepted);
  if(!lastAcceptedEpoch||nowEpoch<lastAcceptedEpoch)return wait;
  uint32_t elapsed=nowEpoch-lastAcceptedEpoch;
  return elapsed>=wait?0:wait-elapsed;
 }
};
}
