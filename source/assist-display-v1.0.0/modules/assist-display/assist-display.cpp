// A display-only provider: no microphone, audio, HA pipeline, LVGL pointers
// or separate MQTT connection. The compatible host owns drawing and expiry.
#include "tactula_module_sdk.h"
#include <cstring>

namespace {
template<size_t N> void put(char (&dest)[N],const char* text){
  size_t i=0;for(;i+1<N&&text[i];++i)dest[i]=text[i];dest[i]=0;
}
bool supported=false,pairing=false;
uint32_t orbOp=TACTULA_X_VOICE_ORB;
char currentStatus[49]="Not paired";
void field(const tactula_native_api* a,const char* key,const char* label,const char* type,const char* value,const char* domain=""){
  auto& x=*a->exchange;
  put(x.widget,key);put(x.title,label);put(x.entity,type);put(x.value,value);
  put(x.secondary,domain);x.width=x.height=x.has_progress=0;
  a->exchange_call(TACTULA_X_FIELD);
}
void status(const tactula_native_api* a,const char* message){
  put(currentStatus,message);auto& x=*a->exchange;put(x.widget,"display");put(x.value,message);
  x.secondary_title[0]=x.secondary[0]=0;x.progress=-1;
  a->exchange_call(TACTULA_X_PUBLISH);
}
void init(const tactula_native_api* a){
  auto& x=*a->exchange;
  put(x.module,"assist-display");put(x.widget,"display");put(x.title,"Assist Display");put(x.icon,"mdi:waveform");
  x.width=3;x.height=1;x.has_progress=0;
  if(a->exchange_call(TACTULA_X_REGISTER))return;
  put(x.entity,"capabilities");x.width=0;
  const auto caps=a->exchange_call(TACTULA_X_DEVICE_INFO)==0?x.width:0u;
  pairing=(caps&TACTULA_CAP_ASSIST_PAIRING)!=0;orbOp=pairing?TACTULA_X_VOICE_ORB:64;
  supported=(caps&TACTULA_CAP_VOICE_ORB)&&(caps&TACTULA_CAP_MQTT_COMMAND)
      &&a->exchange_call(orbOp)==0&&a->exchange_call(TACTULA_X_MQTT_COMMAND)==0;
  put(x.entity,"configuration");put(x.title,"Assist Display");a->exchange_call(TACTULA_X_MENU);
  if(pairing){
    put(x.widget,"pairing");put(x.title,"Pair Assist satellite");
    put(x.value,"Choose a Home Assistant Assist satellite. Leave unpaired to use optional MQTT forwarding.");
    a->exchange_call(TACTULA_X_CARD);
    field(a,"orb_satellite","Assist satellite","ha_entity","","assist_satellite");
    field(a,"orb_heard_entity","Last heard (optional)","ha_entity","","sensor");
    field(a,"orb_reply_entity","Last reply (optional)","ha_entity","","sensor");
  }
  put(x.widget,"orb");put(x.title,"Conversation orb");put(x.value,pairing?"Only display conversation feedback. No audio or microphone is used.":"Pair via the optional Home Assistant MQTT automation.");
  a->exchange_call(TACTULA_X_CARD);
  field(a,"orb_enabled","Show full-screen orb","checkbox","1");
  field(a,"orb_listening","Show listening phase","checkbox","1");
  field(a,"orb_captions","Show conversation captions","checkbox","0");
  field(a,"orb_blue","Listening colour","color","#32b9ff");
  field(a,"orb_violet","Thinking colour","color","#bd72ff");
  field(a,"orb_gold","Speaking colour","color","#ffd64a");
  status(a,supported?(pairing?"Not paired":"Waiting for MQTT"):"Firmware update required");
}
void tick(const tactula_native_api* a){
  if(!supported)return;
  auto& x=*a->exchange;
  // Four is the host's bounded queue size, drain in arrival order.
  for(unsigned i=0;i<4&&a->exchange_call(TACTULA_X_MQTT_COMMAND)==1;++i)
    a->exchange_call(orbOp);
  put(x.widget,"orb-status");x.value[0]=0;
  if(a->exchange_call(orbOp))return;
  const char* labels[]={"Idle","Listening","Thinking","Speaking"};
  if(x.height==3)status(a,"Home Assistant disconnected");
  else if(x.height==1)status(a,"Waiting for satellite state");
  else if(x.width>0&&x.width<4)status(a,labels[x.width]);
  else status(a,x.height==2?"Paired - idle":pairing?"Not paired / MQTT idle":"Waiting for MQTT");
}
}
extern "C" __attribute__((visibility("default"))) void app_main(int argc,char** argv){
  if(argc!=1||!argv||!argv[0])return;
  auto* a=reinterpret_cast<const tactula_native_api*>(argv[0]);
  if(a->abi!=TACTULA_NATIVE_ABI||a->size<sizeof(*a)||!a->exchange||!a->exchange_call)return;
  if(a->event==TACTULA_NATIVE_START){supported=false;init(a);}
  else if(a->event==TACTULA_NATIVE_TICK)tick(a);
  else if(a->event==TACTULA_NATIVE_WEB_STATUS&&pairing){
    auto& x=*a->exchange;put(x.module,"pairing");put(x.widget,"connection");
    put(x.title,"Connection");put(x.value,currentStatus);put(x.entity,"text");x.secondary[0]=0;x.progress=-1;
    a->exchange_call(TACTULA_X_LIVE);
  }
  else if(a->event==TACTULA_NATIVE_STOP)supported=false;
}
