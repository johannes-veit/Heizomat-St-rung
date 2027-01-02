#pragma once
#include <cstdint>
#include <ctime>
namespace hm {
constexpr uint64_t DailyMinUptimeMs=900000, DailyQuietMs=60000, DailySyncMaxSec=21600;
constexpr uint64_t PlannedMicGraceMs=30000;
struct BerlinTime {uint32_t day=0;uint8_t hour=0,minute=0,second=0;};
inline BerlinTime berlinTime(uint32_t epoch){
 if(epoch<1700000000U)return {};
 time_t utc=epoch;struct tm g{};
 if(!gmtime_r(&utc,&g))return {};
 // EU summer time starts/ends at 01:00 UTC on the last Sunday of March/October.
 int month=g.tm_mon+1;
 bool dst=month>3&&month<10;
 if(month==3||month==10){
  bool afterLastSunday=g.tm_mday-g.tm_wday>=25&&(g.tm_wday!=0||g.tm_hour>=1);
  dst=month==3?afterLastSunday:!afterLastSunday;
 }
 time_t local=utc+(dst?7200:3600);struct tm l{};
 if(!gmtime_r(&local,&l))return {};
 return {uint32_t((l.tm_year+1900)*10000+(l.tm_mon+1)*100+l.tm_mday),
         uint8_t(l.tm_hour),uint8_t(l.tm_min),uint8_t(l.tm_sec)};
}
inline bool dailyWindow(const BerlinTime& now,uint32_t lastAttemptEpoch){
 if(!now.day||now.hour!=5||now.minute!=30||lastAttemptEpoch==UINT32_MAX)return false;
 return !lastAttemptEpoch||now.day>berlinTime(lastAttemptEpoch).day;
}
struct DailyInputs {
 bool armed=false,clockFresh=false,quiet=false,healthy=false,network=false,
      symConfirmed=false,storage=false,workersIdle=false,serviceIdle=false;
 uint64_t uptime=0,quietAge=0;
};
inline bool dailyReady(const DailyInputs& s){
 return s.armed&&s.clockFresh&&s.quiet&&s.healthy&&s.network&&s.symConfirmed&&s.storage&&
        s.workersIdle&&s.serviceIdle&&s.uptime>=DailyMinUptimeMs&&s.quietAge>=DailyQuietMs;
}
// Startup-only mic transitions on a deliberate scheduled reboot:
// do not deliver a transient fault/recovery; persistent failure is not hidden.
struct MicNotices {bool fault=false,recovered=false;};
class PlannedMicGate {
 bool pending=false;
 public:
 MicNotices update(uint64_t uptime,bool planned,bool fault,bool recovered){
  if(!planned)return {fault,recovered};
  if(fault&&uptime<PlannedMicGraceMs){pending=true;fault=false;}
  if(pending&&recovered){pending=false;recovered=false;}
  if(pending&&uptime>=PlannedMicGraceMs){pending=false;fault=true;}
  return {fault,recovered};
 }
};
}
