#pragma once
#include <cstddef>
#include <cstdint>
namespace hm {
// RTC-only phase marker. No repeated flash writes for routine operations.
enum class RiskPhase:uint32_t {Idle=0x485a90a1u, Radio=0x485a93b2u, Web=0x485a95c3u};
constexpr uint64_t RadioHoldMs=600000, WebHoldMs=120000;
struct BootHolds {uint64_t radio=0, web=0;};
inline BootHolds bootHolds(uint32_t retained,bool warmFailure){
 if(!warmFailure)return {};
 if(retained==uint32_t(RiskPhase::Radio))return {RadioHoldMs,0};
 if(retained==uint32_t(RiskPhase::Web))return {0,WebHoldMs};
 return {};
}
inline bool holdsActive(uint64_t uptime,uint64_t until){return until&&uptime<until;}
inline bool mayDiscardStoredIncident(bool configIntact,bool armed){return configIntact&&!armed;}
inline bool frameIntegrity(const int16_t* p,size_t n,bool& clipped){
 clipped=false;if(!p||n<2)return false;
 int16_t lo=p[0],hi=p[0];size_t saturated=0;
 for(size_t i=0;i<n;++i){int16_t v=p[i];if(v<lo)lo=v;if(v>hi)hi=v;if(v>=32760||v<=-32760)++saturated;}
 clipped=saturated>0;
 // Flat/disconnected input and widespread ADC saturation are not valid quiet.
 return lo!=hi&&saturated*10<n;
}
}
