#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <array>
#include <algorithm>
namespace hm {
// Time is monotonic milliseconds (64 bit), not local wall time.
struct Config { uint32_t window=180000, duration=300000, maxGap=15000, clear=60000; unsigned count=50; uint32_t minInterval=0; uint8_t useCount=1,useTime=1; };
enum Event { NONE, ALARM, QUIET };
class Alarm {
 Config c; std::array<uint64_t,256> times{}; size_t n=0; uint64_t first=0,last=0; bool started=false,active=false;
 void trim(uint64_t t){size_t k=0; while(k<n && t-times[k]>c.window)++k; if(k){std::move(times.begin()+k,times.begin()+n,times.begin());n-=k;}}
 public:
 explicit Alarm(Config cfg={}):c(cfg){}
 bool valid()const{return c.count>0&&c.count<=times.size()&&c.window>0&&c.duration>0&&c.maxGap>0&&c.clear>c.maxGap&&c.minInterval<=c.maxGap&&c.useCount<=1&&c.useTime<=1&&(c.useCount||c.useTime);}
 bool isActive()const{return active;}
 // Short gaps may preserve a candidate; no alarm is ever emitted by a gap.
 void dataGap(uint64_t t,bool preserveCandidate=false){
  if(active){last=t;return;}
  if(!preserveCandidate||(started&&t-last>c.maxGap)){started=false;n=0;}
 }
 void restoreActive(uint64_t t){active=started=true;first=last=t;n=0;}
 bool qualifying()const{return started&&!active;}
 uint64_t elapsed(uint64_t t)const{return started&&!active&&t>=first?t-first:0;}
 size_t count()const{return n;}
 Event tick(uint64_t t){trim(t); if(active&&t-last>=c.clear){active=false; started=false;n=0;return QUIET;} if(!active&&started&&t-last>c.maxGap){started=false;n=0;}return NONE;}
 Event pulse(uint64_t t){ // caller must call tick before pulse, emit both events if necessary
   if(!valid())return NONE;
   if(started&&t>=last&&t-last<c.minInterval)return NONE;
   if(!started||(!active&&t-last>c.maxGap)){first=t;n=0;started=true;}
   last=t;trim(t); if(n==times.size()){std::move(times.begin()+1,times.end(),times.begin());--n;}times[n++]=t;
   // duration alarm only on new valid pulse, not in silence
   if(!active&&((c.useCount&&n>=c.count)||(c.useTime&&t-first>=c.duration))){active=true;return ALARM;}return NONE;
 }
};
// State of input health, independent from alarm timing. Grace is bounded by the
// last good sample. A long fault always requires a new continuous healthy run.
struct HealthUpdate {bool usable=false,preserve=false,fault=false,recovered=false,reinit=false;};
class AudioHealth {
 uint64_t lastGood=0,badSince=0,goodSince=0,previous=0;
 uint32_t badDebt=0;
 bool confirmed=false,haveGood=false,badRun=false,goodRun=false,faultSent=false,seen=false;
 public:
 explicit AudioHealth(bool restoredFault=false):faultSent(restoredFault){}
 HealthUpdate update(uint64_t t,bool valid){
  HealthUpdate r;
  uint32_t dt=seen?uint32_t(std::min<uint64_t>(1000,t-previous)):20;previous=t;seen=true;
  // A single short dropout is tolerated, but repeated brief dropouts must not
  // masquerade as healthy audio. Recover the debt slowly during valid input.
  if(valid){uint32_t decay=std::max<uint32_t>(1,dt/4);badDebt=badDebt>decay?badDebt-decay:0;}
  else badDebt=std::min<uint32_t>(1000,badDebt+std::max<uint32_t>(20,dt));
  if(haveGood&&t-lastGood>300){confirmed=false;goodRun=false;}
  if(confirmed&&badDebt>=300){confirmed=false;goodRun=false;}
  if(valid){
   if(!goodRun){goodSince=t;goodRun=true;}
   haveGood=true;lastGood=t;
   if(!confirmed&&t-goodSince>=1000){confirmed=true;badDebt=0;}
   if(confirmed){
    r.usable=true;badRun=false;
    if(faultSent){r.recovered=true;faultSent=false;}
   }
  }else goodRun=false;
  if(!r.usable){
   r.preserve=confirmed;
   if(!badRun){badRun=true;badSince=t;}
   if(t-badSince>=5000&&!faultSent){r.fault=true;faultSent=true;}
   r.reinit=t-badSince>=10000;
  }
  return r;
 }
};
struct ToneConfig {float frequency=3000, tolerance=150, minRms=250, minFraction=0.50f; unsigned minFrames=5,maxFrames=100,offFrames=3;uint8_t useHalfFrequency=0;};
struct Frame {float rms=0, fraction=0, peakHz=0;bool match=false;};
// 320 samples at 16 kHz = 20 ms. Hann window; scan frequency bins near target.
struct SpectrumTables {
 std::array<float,320> window{};
 std::array<float,160> coefficients{};
 SpectrumTables(){
  constexpr float pi=3.14159265358979323846f;
  for(size_t i=0;i<window.size();++i)window[i]=0.5f-0.5f*cosf(2*pi*i/(window.size()-1));
  for(size_t i=0;i<coefficients.size();++i)coefficients[i]=2*cosf(2*pi*i/window.size());
 }
};
inline Frame analyse(const int16_t* p,size_t n,const ToneConfig& c,float rate=16000){
 Frame r; if(!p||n<3||n>512||!std::isfinite(rate)||rate<=0||!std::isfinite(c.frequency)||!std::isfinite(c.tolerance)||c.tolerance<0||c.frequency-c.tolerance<=0||c.frequency+c.tolerance>=rate/2)return r;
 constexpr float pi=3.14159265358979323846f; float v[512],mean=0,raw=0,energy=0;
 static const SpectrumTables tables;
 bool cached=n==tables.window.size();
 for(size_t i=0;i<n;i++){mean+=p[i];} mean/=n;
 for(size_t i=0;i<n;i++){float x=p[i]-mean;raw+=x*x;v[i]=x*(cached?tables.window[i]:(0.5f-0.5f*cosf(2*pi*i/(n-1))));energy+=v[i]*v[i];}
 r.rms=sqrtf(raw/n); if(energy<1||r.rms<c.minRms)return r;
 float step=rate/n,best=0;
 // The iPhone recording contains two harmonically related peaks. A different
 // microphone may favor either peak; use the stronger target-band component.
 auto scan=[&](float center,float tolerance){
  int lo=std::max(1,(int)ceilf((center-tolerance)/step)),hi=std::min((int)n/2-1,(int)floorf((center+tolerance)/step));
  for(int k=lo;k<=hi;k++){float q1=0,q2=0,a=cached?tables.coefficients[k]:2*cosf(2*pi*k/n);for(size_t i=0;i<n;i++){float q=v[i]+a*q1-q2;q2=q1;q1=q;}float power=q1*q1+q2*q2-a*q1*q2;if(power>best){best=power;r.peakHz=k*step;}}
 };
 scan(c.frequency,c.tolerance);
 if(c.useHalfFrequency)scan(c.frequency*.5f,c.tolerance*.5f);
 // Hann coherent gain correction: pure bin-centered sine approximately 1.
 r.fraction=std::min(1.0f,3.0f*best/(n*energy));r.match=r.rms>=c.minRms&&r.fraction>=c.minFraction;return r;
}
inline bool validTone(const ToneConfig& c,float rate=16000) {
 return std::isfinite(c.frequency)&&std::isfinite(c.tolerance)&&std::isfinite(c.minRms)&&std::isfinite(c.minFraction)
 &&c.frequency>=200&&c.frequency<=7500&&c.tolerance>=50&&c.tolerance<=1000
 &&c.frequency-c.tolerance>=100&&c.frequency+c.tolerance<rate/2
 &&c.useHalfFrequency<=1&&(!c.useHalfFrequency||(c.frequency-c.tolerance)*.5f>=100)
 &&c.minRms>=1&&c.minRms<=30000&&c.minFraction>=0.1f&&c.minFraction<=0.95f
 &&c.minFrames>=1&&c.maxFrames>=c.minFrames&&c.maxFrames<=500&&c.offFrames>=1&&c.offFrames<=50;
}
// Broad spectral measurement for calibration only; not a claim that the source is the heater.
inline Frame broad(const int16_t* p,size_t n,float rate=16000){
 ToneConfig c;c.frequency=3900;c.tolerance=3700;c.minRms=1;c.minFraction=.35f;
 return analyse(p,n,c,rate);
}
class PulseGate {
 ToneConfig c;unsigned on=0,off=0,span=0;bool seen=false,tooLong=false;
 public:explicit PulseGate(ToneConfig cfg={}):c(cfg){}
 unsigned lastFrames=0;
 void reset(){on=off=span=0;seen=tooLong=false;}
 bool frame(bool hit){
  if(hit){
   seen=true;
   // Count the elapsed span including internal short gaps, not just good frames.
   span=std::min(c.maxFrames+1,span+off+1);off=0;
   if(on<c.maxFrames+1)++on;
   if(span>c.maxFrames)tooLong=true;
   return false;
  }
  if(!seen)return false;
  if(++off<c.offFrames)return false;
  bool good=!tooLong&&on>=c.minFrames&&span<=c.maxFrames;
  lastFrames=span;reset();return good;
 }
};
}
