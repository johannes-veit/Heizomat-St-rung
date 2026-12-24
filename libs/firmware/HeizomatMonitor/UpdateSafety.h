#pragma once
#include <cstddef>
#include <cstdint>
namespace hm {
constexpr char APP_ID[]="HEIZOMAT_MONITOR_ATOMS3U_APP_V1";
constexpr uint32_t MAX_APP_SIZE=0x330000;
struct UpdateReadiness {
 bool armed=false,audioLive=false,alarm=false,qualifying=false,storageOK=false,
      tasksReady=false,calibrating=false,busy=false,restarting=false;
};
inline bool updateAllowed(const UpdateReadiness& s){
 // A disarmed device may be serviced, but no active/qualifying tone, storage
 // fault, stale microphone, calibration, or in-flight send may be ignored.
 return s.audioLive&&!s.alarm&&!s.qualifying&&s.storageOK&&s.tasksReady&&!s.calibrating&&!s.busy&&!s.restarting;
}
class ImageTransfer {
 size_t expected=0,received=0,matched=0;
 bool identity=false,failed=true;
 public:
 bool begin(size_t length,size_t capacity=MAX_APP_SIZE){
  expected=length;received=matched=0;identity=false;
  failed=length<1024||length>capacity||length>MAX_APP_SIZE;
  return !failed;
 }
 bool append(const uint8_t* bytes,size_t length){
  if(failed||!bytes||!length||length>expected-received){failed=true;return false;}
  for(size_t i=0;i<length&&!identity;++i){
   // The marker starts with HEI, which does not repeat within the marker.
   // A proper suffix that is also a prefix can only be H or HE.
   while(matched&&bytes[i]!=uint8_t(APP_ID[matched])){
    size_t fallback=0;
    for(size_t n=1;n<matched;++n){bool eq=true;for(size_t j=0;j<n;++j)if(APP_ID[j]!=APP_ID[matched-n+j]){eq=false;break;}if(eq)fallback=n;}
    matched=fallback;
   }
   if(bytes[i]==uint8_t(APP_ID[matched])&&++matched==sizeof(APP_ID)-1)identity=true;
  }
  received+=length;return true;
 }
 bool complete()const{return !failed&&identity&&received==expected;}
 void abort(){failed=true;}
 size_t size()const{return expected;}
 size_t written()const{return received;}
};
}
