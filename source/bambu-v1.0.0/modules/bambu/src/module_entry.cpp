// Native module entry: original HA backend + Tactula v2 renderer.
#include "tactula_module_sdk.h"
#include "deck_bambu_ha.h"
#include "deck_hms.h"
#include <cstring>
static const tactula_native_api* actionApi=nullptr;
bool nativeBambuHaService(const char* domain,const char* service,const char* entity){
 if(!actionApi)return false;
 auto& x=*actionApi->exchange;
 strlcpy(x.module,domain,sizeof(x.module));strlcpy(x.widget,service,sizeof(x.widget));strlcpy(x.entity,entity,sizeof(x.entity));strlcpy(x.value,"{}",sizeof(x.value));
 return actionApi->exchange_call(TACTULA_X_HA_SERVICE)==0;
}
namespace deckui {bool nativeBambuRender(const tactula_native_api*);void nativeBambuCameraStop();}
namespace {
char serials[deck::PRN_MAX][64]{};
uint64_t reported[deck::PRN_MAX][deck::PRN_ALERT_MAX]{};
// Avoid pointer-bearing static tables in relocatable Xtensa ELF data.
bool addField(const tactula_native_api* a,const char* key,const char* label,const char* kind,const char* initial,uint32_t min=0,uint32_t max=0,const char* options=""){
 auto& x=*a->exchange;strlcpy(x.widget,key,sizeof(x.widget));strlcpy(x.title,label,sizeof(x.title));strlcpy(x.entity,kind,sizeof(x.entity));strlcpy(x.value,initial,sizeof(x.value));strlcpy(x.secondary,options,sizeof(x.secondary));x.width=min;x.height=max;x.has_progress=1;
 return a->exchange_call(TACTULA_X_FIELD)==0;
}
bool card(const tactula_native_api* a,const char* key,const char* title,const char* help=""){
 auto& x=*a->exchange;strlcpy(x.widget,key,sizeof(x.widget));strlcpy(x.title,title,sizeof(x.title));strlcpy(x.value,help,sizeof(x.value));return a->exchange_call(TACTULA_X_CARD)==0;
}
String field(const tactula_native_api* a,const char* key,const char* scope){
 auto& x=*a->exchange;strlcpy(x.widget,key,sizeof(x.widget));strlcpy(x.selection,scope,sizeof(x.selection));x.value[0]=0;
 return a->exchange_call(TACTULA_X_FIELD_READ)==0?String(x.value):String();
}
void live(const tactula_native_api* a,const char* cardKey,const char* key,const char* label,const char* value,const char* kind="text",int progress=-1,const char* detail=""){
 auto& x=*a->exchange;strlcpy(x.module,cardKey,sizeof(x.module));strlcpy(x.widget,key,sizeof(x.widget));strlcpy(x.title,label,sizeof(x.title));strlcpy(x.value,value,sizeof(x.value));strlcpy(x.entity,kind,sizeof(x.entity));strlcpy(x.secondary,detail,sizeof(x.secondary));x.progress=progress;a->exchange_call(TACTULA_X_LIVE);
}
void reportAlert(const tactula_native_api* a,const char* serial,const String& name,const deck::PrinterAlert& alert,bool persistent){
 auto& x=*a->exchange;char code[48];
 if(alert.printError)deck::printErrorFormatCode(alert.code,code,sizeof(code));
 else deck::hmsFormatCode(alert.attr,alert.code,code,sizeof(code));
 // Per-printer key, bounded to the exchange widget field.
 uint32_t hash=2166136261u;for(const char* p=serial;*p;++p)hash=(hash^(uint8_t)*p)*16777619u;
 const uint64_t key=alert.key();hash=(hash^(uint32_t)key)*16777619u;hash=(hash^(uint32_t)(key>>32))*16777619u;
 snprintf(x.widget,sizeof(x.widget),"alert_%08lx",(unsigned long)hash);
 strlcpy(x.title,name.c_str(),sizeof(x.title));strlcpy(x.entity,alert.sev<=2?"error":"warning",sizeof(x.entity));
 String msg=deck::printerAlertText(alert);strlcpy(x.value,msg.c_str(),sizeof(x.value));strlcpy(x.secondary,code,sizeof(x.secondary));x.has_progress=persistent?1:0;
 a->exchange_call(TACTULA_X_NOTIFICATION);
}
void webStatus(const tactula_native_api* a){
 auto& x=*a->exchange;char serial[64];strlcpy(serial,x.selection,sizeof(serial));
 auto* p=new deck::PrinterState();if(!p)return;
 bool known=deck::printerHaRead(serial,*p);bool online=known&&p->link==deck::PRN_ONLINE;
 live(a,"status","connection","Connection",online?"Online":known?"Connecting":"Not connected");
 if(online){
  deck::PrinterAlert alerts[deck::PRN_ALERT_MAX]{};
  const auto count=deck::printerAlerts(*p,alerts,deck::PRN_ALERT_MAX);
  for(unsigned j=0;j<count;++j){char key[24],code[48];snprintf(key,sizeof(key),"alert_%u",j);if(alerts[j].printError)deck::printErrorFormatCode(alerts[j].code,code,sizeof(code));else deck::hmsFormatCode(alerts[j].attr,alerts[j].code,code,sizeof(code));live(a,"status",key,code,deck::printerAlertText(alerts[j]).c_str(),"alert");}
  live(a,"status","job","Print job",p->job[0]?p->job:"Idle","progress",p->progress);
  char b[64];snprintf(b,sizeof(b),"%u%%",p->progress);live(a,"status","progress","Progress",b);
  snprintf(b,sizeof(b),"%uh %um",p->remainingMin/60,p->remainingMin%60);live(a,"status","remaining","Time left",b);
  snprintf(b,sizeof(b),"%u / %u",p->layer,p->totalLayers);live(a,"status","layers","Layer",b);
  if(isfinite(p->nozzle[0])){snprintf(b,sizeof(b),"%.1f / %.1f C",p->nozzle[0],p->nozzleTarget[0]);live(a,"status","nozzle","Nozzle",b);}
  if(isfinite(p->bed)){snprintf(b,sizeof(b),"%.1f / %.1f C",p->bed,p->bedTarget);live(a,"status","bed","Bed",b);}
  if(isfinite(p->chamber)){snprintf(b,sizeof(b),"%.1f C",p->chamber);live(a,"status","chamber","Chamber",b);}
  for(unsigned i=0;i<p->amsCount&&i<deck::PRN_AMS_UNITS;++i){
   const auto& unit=p->ams[i];if(!unit.present)continue;char key[24],title[48];
   snprintf(key,sizeof(key),"ams_%u",i);snprintf(title,sizeof(title),"AMS %u",i+1);
   if(unit.humidity!=255)snprintf(b,sizeof(b),"Humidity %u%%",unit.humidity);else strcpy(b,"Humidity unavailable");
   live(a,"ams",key,title,b);
   for(unsigned j=0;j<unit.slots&&j<deck::PRN_AMS_SLOTS;++j){const auto& tray=unit.tray[j];snprintf(key,sizeof(key),"ams_%u_%u",i,j);snprintf(title,sizeof(title),"AMS %u - slot %u",i+1,j+1);snprintf(b,sizeof(b),"#%06lx",(unsigned long)(tray.rgb&0xffffff));live(a,"ams",key,title,tray.present?tray.type:"Empty","text",-1,tray.present?b:"");}
  }
 }
 live(a,"light","light_state","Chamber light",p->light==1?"On":p->light==0?"Off":"Unavailable");
 delete p;
}
bool addWidget(const tactula_native_api* a,const char* key,const char* title,const char* icon,uint32_t w,uint32_t h,uint32_t frame){
 auto& x=*a->exchange;
 strlcpy(x.module,"bambu",sizeof(x.module));strlcpy(x.widget,key,sizeof(x.widget));
 strlcpy(x.title,title,sizeof(x.title));strlcpy(x.icon,icon,sizeof(x.icon));
 x.width=w;x.height=h;x.has_progress=0;
 if(a->exchange_call(TACTULA_X_REGISTER)||a->exchange_call(TACTULA_X_RENDER_PERSISTENT))return false;
 x.width=frame;if(a->exchange_call(TACTULA_X_RENDER_INTERVAL))return false;
 strlcpy(x.entity,"appearance",sizeof(x.entity));strlcpy(x.title,"Appearance",sizeof(x.title));strlcpy(x.secondary,"dashboard|classic",sizeof(x.secondary));strlcpy(x.value,"dashboard",sizeof(x.value));
 a->exchange_call(TACTULA_X_WIDGET_OPTION);
 if(!strcmp(key,"ams")||!strcmp(key,"slots")){
   strlcpy(x.entity,"ams_unit",sizeof(x.entity));strlcpy(x.title,"AMS unit",sizeof(x.title));strlcpy(x.secondary,"1|2|3|4|5|6",sizeof(x.secondary));strlcpy(x.value,"1",sizeof(x.value));a->exchange_call(TACTULA_X_WIDGET_OPTION);
 }
 return true;
}
}
extern "C" int app_main(int argc,char** argv){
 if(argc!=1||!argv||!argv[0])return -1;
 const auto* a=reinterpret_cast<const tactula_native_api*>(argv[0]);
 if(a->abi!=TACTULA_NATIVE_ABI||a->size<sizeof(*a)||!a->exchange||!a->exchange_call)return -1;
 auto& x=*a->exchange;
 if(a->event==TACTULA_NATIVE_START){
   strlcpy(x.title,"Printer",sizeof(x.title));strlcpy(x.entity,"bambu_lab",sizeof(x.entity));x.width=deck::PRN_MAX;
   if(a->exchange_call(TACTULA_X_SETTING))return -1;
   strlcpy(x.title,"Bambu printer",sizeof(x.title));strlcpy(x.entity,"homeassistant",sizeof(x.entity));
   if(a->exchange_call(TACTULA_X_MENU)==0){
     if(card(a,"status","Printer status")){
       if(!card(a,"ams","AMS")||!card(a,"light","Chamber light")||
          !addField(a,"light_on","Turn on","action","")||!addField(a,"light_off","Turn off","action","")||
          !card(a,"connection","Printer connection","Home Assistant connection is supported. Direct LAN is not yet available.")||
          !addField(a,"enabled","Enable printer","checkbox","1")||
          !addField(a,"display_name","Printer display name","text",""))return -1;
     }
     if(!addField(a,"camera","Home Assistant camera entity","camera","")||
        !addField(a,"camera_refresh","Camera refresh (seconds)","number","60",5,3600))return -1;
   }
   memset(serials,0,sizeof(serials));memset(reported,0,sizeof(reported));
   if(!addWidget(a,"hero","Printer status","mdi:printer-3d",4,2,85) ||
      !addWidget(a,"summary","Printer summary","mdi:printer-3d",2,2,1000) ||
      !addWidget(a,"temperatures","Temperatures","mdi:thermometer",2,2,1000) ||
      !addWidget(a,"nozzle_left","Left nozzle","mdi:printer-3d-nozzle",2,1,1000) ||
      !addWidget(a,"nozzle_right","Right nozzle","mdi:printer-3d-nozzle",2,1,1000) ||
      !addWidget(a,"bed","Bed temperature","mdi:thermometer",2,1,1000) ||
      !addWidget(a,"chamber","Chamber temperature","mdi:thermometer",2,1,1000) ||
      !addWidget(a,"filament","Filament","mdi:printer-3d",2,2,165) ||
      !addWidget(a,"layer","Print layers","mdi:layers-triple-outline",2,1,1000) ||
      !addWidget(a,"light","Chamber light","mdi:lightbulb",2,1,1000) ||
      !addWidget(a,"ams","AMS","mdi:printer-3d",4,2,165) ||
      !addWidget(a,"slots","AMS slots","mdi:printer-3d",4,2,1000))return -1;
   return 0;
 }
 if(a->event==TACTULA_NATIVE_STOP){deckui::nativeBambuCameraStop();deck::printersHaSet({});return 0;}
 if(a->event==TACTULA_NATIVE_RENDER){
   if(!deckui::nativeBambuRender(a))return -1;
   return a->exchange_call(TACTULA_X_RENDER_DONE);
 }
 if(a->event==TACTULA_NATIVE_WEB_STATUS){webStatus(a);return 0;}
 if(a->event==TACTULA_NATIVE_WEB_ACTION){
   bool on=!strcmp(x.widget,"light_on"),off=!strcmp(x.widget,"light_off");
   actionApi=a;bool ok=(on||off)&&deck::printerHaLight(x.selection,on);actionApi=nullptr;
   x.progress=ok?1:0;return a->exchange_call(TACTULA_X_WEB_ACTION);
 }
 if(a->event==TACTULA_NATIVE_ACTION){
   actionApi=a;
   if(a->action_id==2){
     auto* state=new deck::PrinterState();if(state){if(deck::printerHaRead(x.selection,*state)&&state->link==deck::PRN_ONLINE){const auto alert=deck::printerAlert(*state);if(alert.sev){char serial[64];strlcpy(serial,x.selection,sizeof(serial));String name=field(a,"display_name",serial);if(!name.length())name="Bambu printer";reportAlert(a,serial,name,alert,false);}}delete state;}
   }
   if(a->action_id==1){deck::PrinterState s{};if(deck::printerHaRead(x.selection,s)&&s.link==deck::PRN_ONLINE&&s.light>=0)deck::printerHaLight(x.selection,!s.light);}
   actionApi=nullptr;
   return 0;
 }
 if(a->event!=TACTULA_NATIVE_TICK)return 0;
 char next[deck::PRN_MAX][64]{};size_t n=0;
 for(;n<deck::PRN_MAX;++n){x.selection_index=n;if(a->exchange_call(TACTULA_X_SELECTION))break;strlcpy(next[n],x.selection,sizeof(next[n]));}
 if(memcmp(next,serials,sizeof(next))){
   std::vector<deck::PrinterHaDef> defs;
   for(size_t i=0;i<n;++i)defs.push_back({next[i],next[i]});
   deck::printersHaSet(defs);for(size_t i=0;i<n;++i)deck::printerHaPower(next[i],true);
   memset(reported,0,sizeof(reported));memcpy(serials,next,sizeof(serials));
 }
 for(size_t i=0;i<n;++i)deck::printerHaPower(next[i],field(a,"enabled",next[i])!="0");
 deck::printersHaTick();
 auto* state=new deck::PrinterState();
 if(state){
   for(size_t i=0;i<n;++i){
     const bool enabled=field(a,"enabled",next[i])!="0";
     String name=field(a,"display_name",next[i]);
     *state=deck::PrinterState{};
     bool known=deck::printerHaRead(next[i],*state);
     if(!name.length()&&known&&state->friendlyName[0])name=state->friendlyName;
     if(!name.length())name="Bambu printer";
     if(enabled&&known&&state->link==deck::PRN_ONLINE){
       deck::PrinterAlert alerts[deck::PRN_ALERT_MAX]{};
       uint64_t current[deck::PRN_ALERT_MAX]{};
       const auto count=deck::printerAlerts(*state,alerts,deck::PRN_ALERT_MAX);
       for(unsigned j=0;j<count;++j){const uint64_t key=alerts[j].key();current[j]=key;bool seen=false;for(auto old:reported[i])if(old==key)seen=true;if(alerts[j].fresh&&!seen)reportAlert(a,next[i],name,alerts[j],true);}
       memcpy(reported[i],current,sizeof(current));
     }
     const char* status=!enabled?"Disabled":known&&state->link==deck::PRN_ONLINE?"Connected":known&&state->link==deck::PRN_FAILED?"Disconnected":"Connecting";
     const char* colour=!enabled?"neutral":known&&state->link==deck::PRN_ONLINE?"connected":known&&state->link==deck::PRN_FAILED?"error":"pending";
     strlcpy(x.selection,next[i],sizeof(x.selection));strlcpy(x.title,name.c_str(),sizeof(x.title));
     strlcpy(x.entity,colour,sizeof(x.entity));strlcpy(x.value,status,sizeof(x.value));
     strlcpy(x.secondary,"Via Home Assistant",sizeof(x.secondary));a->exchange_call(TACTULA_X_CONNECTION);
   }
   delete state;
 }
 return 0;
}
