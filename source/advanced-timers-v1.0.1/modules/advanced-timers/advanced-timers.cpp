// Native timers: all state on firmware owner loop; no workers or retained LVGL objects.
#include "tactula_module_sdk.h"
#include "timer_core.h"
#include <Arduino.h>
#include <lvgl.h>
#include <stdlib.h>
namespace {
using namespace timers;
Timer slots[LIMIT]{};
enum Scope : uint8_t { Local, Room, Global };
Scope scopes[LIMIT]{};
constexpr unsigned MIRROR_LIMIT=6, DISPLAY_LIMIT=LIMIT+MIRROR_LIMIT;
struct Mirror { Timer timer; char key[32]{}, paintedKey[32]{}; Scope scope=Local; };
Mirror mirrors[MIRROR_LIMIT]{};
const char* scopeName(Scope scope){return scope==Global?"global":scope==Room?"room":"local";}
Scope parseScope(const char* name){return !strcmp(name,"global")?Global:!strcmp(name,"room")?Room:Local;}
const Timer& displayTimer(unsigned i){return i<LIMIT?slots[i]:mirrors[i-LIMIT].timer;}
unsigned focus=0, customSeconds=300, sequence=0;
uint32_t runIds[LIMIT]{};
// Owner-loop observation only, never retain LVGL objects. A recent positive
// countdown may still be on screen when the background tick reaches zero.
constexpr uint32_t LOCAL_FRAME_MS=500, DISPLAY_RECENT_MS=1500;
struct DisplayObservation {uint32_t run=0,at=0,deferredRun=0,deferredAt=0;bool positive=false;};
DisplayObservation display[LIMIT]{};
void observe(unsigned i,uint32_t now,bool positive){
  auto& d=display[i];d.run=runIds[i];d.at=now;d.positive=positive;
}
char status[64]{};
bool soundSupported=false,mqttSupported=false,outputSupported=false,globalSupported=false,stateSupported=false,repeatSupported=false;
uint32_t stateInstance=0,stateAckRun=0;
char stateAck[33]{};bool stateAckOk=false;
constexpr unsigned PREV=1,NEXT=2,EDIT=3,START=4,BACK=5,NAME=6,NAME_PRESET=7,NAME_OK=30,NAME_CANCEL=31,NAME_CLEAR=32,SCOPE=33,PRESET=10,ADJUST=20,CONTROL=100,HA=200;
constexpr unsigned SLOT_BASE=24, SLOT_CHILDREN=10, LABELS=SLOT_BASE+DISPLAY_LIMIT*SLOT_CHILDREN;
constexpr unsigned NAME_INPUT=LABELS, NAME_KEYBOARD=LABELS+1, EDITOR_MARKER=LABELS+2, EDITOR_NAME=LABELS+3, CHILDREN=LABELS+4;
bool painted[CHILDREN]{};
const char* defaults[]={"1","5","10","30"};
const char* names[]={"1 minute","5 minutes","10 minutes","30 minutes"};
const unsigned defaultsSeconds[]={60,300,600,1800};
void put(char* d,size_t n,const char* s){strlcpy(d,s,n);}
int mn(int a,int b){return a<b?a:b;}
int mx(int a,int b){return a>b?a:b;}
void readField(const tactula_native_api* a,const char* key,char* out,size_t n,const char* fallback){
  auto& x=*a->exchange;put(x.widget,sizeof(x.widget),key);
  put(out,n,a->exchange_call(TACTULA_X_FIELD_READ)==0&&x.value[0]?x.value:fallback);
}
Scope defaultScope(const tactula_native_api* a){
  if(!stateSupported)return Local;
  char value[16];readField(a,"timer_scope",value,sizeof(value),"room");return parseScope(value);
}
bool mirrorEnabled(const tactula_native_api* a){
  char value[4];readField(a,"mirror_enabled",value,sizeof(value),"1");return stateSupported&&!strcmp(value,"1");
}
void preset(const tactula_native_api* a,unsigned i,unsigned& sec,char* name,size_t n){
  char key[24],value[16];snprintf(key,sizeof(key),"preset%u_minutes",i+1);
  readField(a,key,value,sizeof(value),defaults[i]);int m=atoi(value);
  sec=m>=1&&m<=1439?unsigned(m)*60:defaultsSeconds[i];
  snprintf(key,sizeof(key),"preset%u_name",i+1);readField(a,key,name,n,names[i]);
}
void notify(const tactula_native_api* a,unsigned i){
  auto& x=*a->exchange;auto& t=slots[i];
  char sound[129]{},output[32]{},player[64]{};
  if(soundSupported)readField(a,"finished_sound",sound,sizeof(sound),"");
  if(outputSupported){
    readField(a,"finished_output",output,sizeof(output),"Use notification settings");
    readField(a,"finished_player",player,sizeof(player),"");
  }
  bool repeat=false; unsigned estimatedSeconds=0;
  if(repeatSupported){
    char enabled[4], estimate[8];
    readField(a,"finished_repeat",enabled,sizeof(enabled),"1");
    repeat=!strcmp(enabled,"1");
    if(repeat){
      readField(a,"finished_repeat_duration",estimate,sizeof(estimate),"10");
      const int seconds=atoi(estimate);estimatedSeconds=seconds>=0&&seconds<=600?unsigned(seconds):10;
    }
  }
  const char* route=!strcmp(output,"Tactula speaker")?"local":!strcmp(output,"Home Assistant player")?"remote":
    !strcmp(output,"Both")?"both":!strcmp(output,"Silent")?"silent":"";
  // One stable notification ID per run, including after slot reuse.
  snprintf(x.widget,sizeof(x.widget),"done_%lu",(unsigned long)runIds[i]);
  put(x.title,sizeof(x.title),"Timer finished");snprintf(x.value,sizeof(x.value),"%s is ready.",t.name);
  put(x.entity,sizeof(x.entity),"info");x.secondary[0]=0;x.has_progress=1;
  if(soundSupported&&sound[0])put(x.secondary,sizeof(x.secondary),sound);
  // Never retry a failed sound-enabled notification via the old operation:
  // the host may be temporarily queue-full; retain this run's pending flag.
  if(route[0]||repeat){
    put(x.unit,sizeof(x.unit),route);
    put(x.selection,sizeof(x.selection),(!strcmp(route,"remote")||!strcmp(route,"both"))?player:"");
  }
  if(repeat)x.width=estimatedSeconds;
  if(!a->exchange_call(repeat?TACTULA_X_NOTIFICATION_REPEAT:route[0]?TACTULA_X_NOTIFICATION_OUTPUT:soundSupported&&sound[0]?TACTULA_X_NOTIFICATION_SOUND:TACTULA_X_NOTIFICATION))t.pending=false;
  if(repeat)x.width=0;
  if(route[0]||repeat){x.unit[0]=0;x.selection[0]=0;}
}
void tick(const tactula_native_api* a,uint32_t now){
  for(unsigned i=0;i<LIMIT;++i){
    auto& v=slots[i];v.update(now);if(!v.pending)continue;
    auto& d=display[i];
    // Keep the real monotonic deadline; if a recent frame still shows a
    // positive time, allow a render pass to paint zero before opening the
    // modal. Never wait indefinitely for a hidden/blocked surface.
    if(d.run==runIds[i]&&d.positive&&now-d.at<DISPLAY_RECENT_MS){
      if(d.deferredRun!=runIds[i]){d.deferredRun=runIds[i];d.deferredAt=now;continue;}
      if(now-d.deferredAt<LOCAL_FRAME_MS)continue;
    }
    notify(a,i);
  }
}
void publishGlobal(const tactula_native_api* a,uint32_t now){
  if(!globalSupported)return;
  char enabled[4];readField(a,"global_indicator",enabled,sizeof(enabled),"1");
  auto& x=*a->exchange;
  unsigned count=0;const Timer* best=nullptr;const Timer* paused=nullptr;
  if(!strcmp(enabled,"1"))for(unsigned i=0;i<DISPLAY_LIMIT;++i){
    const auto& v=displayTimer(i);
    if(v.mode==Running){++count;if(!best||v.remaining(now)<best->remaining(now))best=&v;}
    else if(v.mode==Paused){++count;if(!paused||v.remaining(now)<paused->remaining(now))paused=&v;}
  }
  if(!best)best=paused;
  put(x.widget,sizeof(x.widget),"local");x.width=count;x.value[0]=0;
  if(best){
    unsigned sec=seconds(best->remaining(now));char value[24],extra[8]{};
    if(sec>=3600)durationText(sec,value,sizeof(value));else snprintf(value,sizeof(value),"%02u:%02u",sec/60,sec%60);
    if(count>1){extra[0]=' ';extra[1]='+';snprintf(extra+2,sizeof(extra)-2,"%u",count-1);}
    snprintf(x.value,sizeof(x.value),"%s%s%s",best->mode==Paused?"II ":"",value,extra);
  }
  a->exchange_call(TACTULA_X_GLOBAL_STATUS);
}
void start(uint32_t now,unsigned sec,const char* name,Scope scope=Local){
  for(unsigned i=0;i<LIMIT;++i)if(slots[i].mode==Empty){
    char generated[49];runIds[i]=++sequence;if(!name[0]){snprintf(generated,sizeof(generated),"Timer %u",sequence);name=generated;}
    slots[i].start(now,sec,name);scopes[i]=scope;focus=i;status[0]=0;return;
  }
  put(status,sizeof(status),"All six slots used. Clear a timer.");
}
// Like Music Assistant, keep UI-only state on each host-owned surface. A page
// rebuild destroys the draft without retaining any LVGL pointer in module state.
enum EditMode { Browsing, Editing, Naming };
struct Editor {
  lv_obj_t* root;
  unsigned mode=Browsing,seconds=customSeconds,choice=0; Scope scope=Local;
  explicit Editor(lv_obj_t* r):root(r){
    const char* marker=lv_label_get_text(lv_obj_get_child(root,EDITOR_MARKER));
    unsigned m=0,sec=0,c=0,sc=0;
    if(sscanf(marker,"%u:%u:%u:%u",&m,&sec,&c,&sc)>=3&&m<=Naming&&sec>=1&&sec<=MAX_SECONDS&&c<=4&&sc<=Global){mode=m;seconds=sec;choice=c;scope=Scope(sc);}
  }
  void save() const {
    char marker[32];snprintf(marker,sizeof(marker),"%u:%u:%u:%u",mode,seconds,choice,unsigned(scope));
    auto* o=lv_obj_get_child(root,EDITOR_MARKER);
    if(strcmp(lv_label_get_text(o),marker))lv_label_set_text(o,marker);
  }
  const char* name() const {return lv_label_get_text(lv_obj_get_child(root,EDITOR_NAME));}
  void setName(const char* value){lv_label_set_text(lv_obj_get_child(root,EDITOR_NAME),value);}
  lv_obj_t* input() const {return lv_obj_get_child(root,NAME_INPUT);}
};
// The saved Timer name has space for 48 UTF-8 bytes plus NUL. LVGL limits
// characters, not bytes, so reject oversized text rather than split a glyph.
bool normalizeName(const char* value,char (&out)[49]){
  while(*value==' '||*value=='\t'||*value=='\r'||*value=='\n')++value;
  size_t len=strlen(value);
  while(len&&(value[len-1]==' '||value[len-1]=='\t'||value[len-1]=='\r'||value[len-1]=='\n'))--len;
  if(len>=sizeof(out))return false;
  memcpy(out,value,len);out[len]=0;return true;
}
// The host owns the configured broker, validates freshness and hands off a
// bounded command on the normal background tick. No UI or HA is required.
void remoteCommands(const tactula_native_api* a,uint32_t now){
  if(!mqttSupported)return;
  char enabled[4];readField(a,"mqtt_enabled",enabled,sizeof(enabled),"1");
  auto& x=*a->exchange;
  for(unsigned i=0;i<4&&a->exchange_call(TACTULA_X_MQTT_COMMAND)==1;++i){
    // New scoped commands carry instance:request:target. Correlate the
    // accepted/rejected result with the next complete state heartbeat.
    const char* scoped=nullptr;
    if(stateSupported){
      char prefix[16];snprintf(prefix,sizeof(prefix),"%lu:",(unsigned long)stateInstance);
      if(!strncmp(x.value,prefix,strlen(prefix)))scoped=x.value+strlen(prefix);
    }
    const bool scopedStart=!strcmp(x.widget,"start_id")||!strcmp(x.widget,"start_local_id")||!strcmp(x.widget,"start_room_id")||!strcmp(x.widget,"start_global_id");
    const bool scopedAction=scopedStart||!strcmp(x.widget,"pause_id")||
      !strcmp(x.widget,"resume_id")||!strcmp(x.widget,"cancel_id")||
      !strcmp(x.widget,"restart_id")||!strcmp(x.widget,"add_seconds_id")||
      !strcmp(x.widget,"subtract_seconds_id")||!strcmp(x.widget,"finish_id");
    if(scopedAction){
      if(!scoped)continue;
      const char* sep=strchr(scoped,':');if(!sep||sep-scoped!=32)continue;
      bool valid=true;for(const char* p=scoped;p<sep;++p)
        if(!((*p>='0'&&*p<='9')||(*p>='a'&&*p<='f')))valid=false;
      if(!valid)continue;
      if(!strncmp(stateAck,scoped,32))continue; // duplicate last request
      memcpy(stateAck,scoped,32);stateAck[32]=0;stateAckOk=false;stateAckRun=0;
      scoped=sep+1;
      if(strcmp(enabled,"1"))continue;
      if(scopedStart){
        const Scope scope=!strcmp(x.widget,"start_global_id")?Global:!strcmp(x.widget,"start_room_id")?Room:!strcmp(x.widget,"start_local_id")?Local:Local;
        char name[49];if(!normalizeName(scoped,name))continue;
        bool exists=false;unsigned free=LIMIT;
        for(unsigned j=0;j<LIMIT;++j){
          if(slots[j].mode==Empty){if(free==LIMIT)free=j;}
          else if(!strcmp(slots[j].name,name))exists=true;
        }
        if(x.width>=1&&x.width<=MAX_SECONDS&&free!=LIMIT&&(!name[0]||!exists)){
          start(now,x.width,name,scope);stateAckRun=runIds[free];stateAckOk=true;
        }
        continue;
      }
      char* end=nullptr;unsigned long id=strtoul(scoped,&end,10);
      if(!id||!end||*end||scoped[0]<'0'||scoped[0]>'9')continue;
      for(unsigned j=0;j<LIMIT;++j)if(slots[j].mode!=Empty&&runIds[j]==id){
        auto& t=slots[j];stateAckRun=runIds[j];
        if(!strcmp(x.widget,"cancel_id")){t=Timer{};stateAckOk=true;}
        else if(!strcmp(x.widget,"restart_id")){t.restart(now);runIds[j]=++sequence;stateAckRun=runIds[j];stateAckOk=true;}
        else if(!strcmp(x.widget,"pause_id")&&t.mode==Running){t.toggle(now);stateAckOk=true;}
        else if(!strcmp(x.widget,"resume_id")&&t.mode==Paused){t.toggle(now);stateAckOk=true;}
        else if(t.mode==Running||t.mode==Paused){
          const uint32_t r=t.remaining(now);
          if(!strcmp(x.widget,"finish_id")){t.mode=Finished;t.left=0;t.pending=true;stateAckOk=true;}
          else if(x.width>=1&&x.width<=MAX_SECONDS){
            const uint32_t delta=x.width*1000u;
            if(!strcmp(x.widget,"add_seconds_id")&&delta<=MAX_SECONDS*1000u-r){
              if(t.mode==Running)t.deadline+=delta;else t.left+=delta;
              t.total=t.total>MAX_SECONDS*1000u-delta?MAX_SECONDS*1000u:t.total+delta;stateAckOk=true;
            }else if(!strcmp(x.widget,"subtract_seconds_id")){
              if(delta>=r){t.mode=Finished;t.left=0;t.pending=true;}
              else if(t.mode==Running)t.deadline-=delta;else t.left-=delta;
              stateAckOk=true;
            }
          }
        }
        break;
      }
      continue;
    }
    if(strcmp(enabled,"1"))continue; // legacy commands still drained when disabled
    char name[49];if(!normalizeName(x.value,name))continue;
    const unsigned duration=x.width;
    unsigned target=LIMIT,matches=0;
    if(name[0])for(unsigned j=0;j<LIMIT;++j)if(slots[j].mode!=Empty&&!strcmp(slots[j].name,name)){target=j;++matches;}
    if(!strcmp(x.widget,"start")){
      // Named duplicate starts are deliberately refused, not silently restarted.
      if(duration>=1&&duration<=MAX_SECONDS&&!matches)start(now,duration,name);
      continue;
    }
    if(matches!=1)continue;
    auto& t=slots[target];
    if(!strcmp(x.widget,"pause")&&t.mode==Running)t.toggle(now);
    else if(!strcmp(x.widget,"resume")&&t.mode==Paused)t.toggle(now);
    else if(!strcmp(x.widget,"cancel"))t=Timer{};
    else if(!strcmp(x.widget,"restart")){t.restart(now);runIds[target]=++sequence;}
    else if(!strcmp(x.widget,"add_minute"))t.addMinute(now);
  }
}
void readMirrors(const tactula_native_api* a,uint32_t now){
  if(!mirrorEnabled(a)){for(auto& m:mirrors)m=Mirror{};return;}
  auto& x=*a->exchange;bool seen[MIRROR_LIMIT]{};
  for(unsigned row=0;row<MIRROR_LIMIT;++row){
    put(x.widget,sizeof(x.widget),"mirror");x.selection_index=row;
    if(a->exchange_call(TACTULA_X_MQTT_STATE)!=1)break;
    if(!x.title[0]||strlen(x.title)>=sizeof(mirrors[0].key)||!x.height||x.height>MAX_SECONDS||
       x.width>x.height||x.progress<1||unsigned(x.progress)>x.height)continue;
    unsigned i=0;for(;i<MIRROR_LIMIT;++i)if(!strcmp(mirrors[i].key,x.title))break;
    if(i==MIRROR_LIMIT){for(i=0;i<MIRROR_LIMIT;++i)if(!mirrors[i].key[0])break;}
    if(i==MIRROR_LIMIT)continue;
    auto& m=mirrors[i];seen[i]=true;
    put(m.key,sizeof(m.key),x.title);m.scope=parseScope(x.unit);
    auto& t=m.timer;t=Timer{};put(t.name,sizeof(t.name),x.value);t.original=x.progress*1000u;t.total=x.height*1000u;
    t.mode=!strcmp(x.secondary,"running")?Running:!strcmp(x.secondary,"paused")?Paused:Finished;
    t.left=x.width*1000u;t.deadline=now+t.left; if(t.mode==Finished)t.left=0;
  }
  for(unsigned i=0;i<MIRROR_LIMIT;++i)if(!seen[i])mirrors[i]=Mirror{};
}
void publishState(const tactula_native_api* a,uint32_t now){
  if(!stateSupported)return;
  char enabled[4],primary[4];readField(a,"mqtt_enabled",enabled,sizeof(enabled),"1");
  readField(a,"room_primary",primary,sizeof(primary),"0");
  const Scope scope=defaultScope(a);const bool mirrored=mirrorEnabled(a);
  auto& x=*a->exchange;
  put(x.widget,sizeof(x.widget),"begin");put(x.unit,sizeof(x.unit),scopeName(scope));
  put(x.secondary,sizeof(x.secondary),primary);x.selection_index=mirrored;x.width=mqttSupported&&!strcmp(enabled,"1");
  put(x.value,sizeof(x.value),stateAck);x.has_progress=stateAckOk;x.height=stateAckRun;
  if(a->exchange_call(TACTULA_X_MQTT_STATE))return;
  for(unsigned i=0;i<LIMIT;++i){
    const auto& t=slots[i];if(t.mode==Empty)continue;
    put(x.widget,sizeof(x.widget),"row");put(x.value,sizeof(x.value),t.name);
    put(x.secondary,sizeof(x.secondary),t.mode==Running?"running":t.mode==Paused?"paused":"finished");
    x.selection_index=runIds[i];x.width=seconds(t.remaining(now));x.height=seconds(t.total);x.progress=seconds(t.original);put(x.unit,sizeof(x.unit),scopeName(scopes[i]));
    if(a->exchange_call(TACTULA_X_MQTT_STATE))return;
  }
  put(x.widget,sizeof(x.widget),"commit");a->exchange_call(TACTULA_X_MQTT_STATE);
}
void defaultName(const tactula_native_api* a,Editor& editor){
  char name[129],normalized[49];readField(a,"custom_name",name,sizeof(name),"");
  editor.setName(normalizeName(name,normalized)?normalized:"");
}
void hide(lv_obj_t* r,unsigned i){auto* o=lv_obj_get_child(r,i);if(o)lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);}
void label(const tactula_native_api* a,lv_obj_t* r,unsigned i,const char* s,int px,uint32_t fg,int x,int y,int w,int h,bool fill=false,uint32_t bg=0){
  auto* o=lv_obj_get_child(r,i);if(!o||w<=0||h<=0||!s[0])return;
  auto* f=(const lv_font_t*)a->theme_font(px);if(f)lv_obj_set_style_text_font(o,f,0);
  lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);lv_obj_set_style_text_color(o,lv_color_hex(fg),0);
  lv_obj_set_style_bg_opa(o,fill?LV_OPA_COVER:LV_OPA_TRANSP,0);
  if(fill){lv_obj_set_style_bg_color(o,lv_color_hex(bg),0);lv_obj_set_style_radius(o,8,0);}
  // LVGL labels otherwise align their text against the top of tall buttons.
  const int lines=strchr(s,'\n')?2:1;
  lv_obj_set_style_pad_top(o,mx(0,(h-(px+6)*lines)/2),LV_PART_MAIN);
  lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);if(strcmp(lv_label_get_text(o),s))lv_label_set_text(o,s);
  lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);if(i<CHILDREN)painted[i]=true;
}
void button(const tactula_native_api* a,lv_obj_t* r,unsigned i,const char* s,const tactula_native_theme& t,int x,int y,int w,int h,int px=16){
  label(a,r,i,s,px,t.text,x,y,w,h,true,t.chip);
}
void create(const tactula_native_api* a,lv_obj_t* r,bool local,bool ha){
  unsigned count=local?LABELS:ha?10:3;
  for(unsigned i=0;i<count;++i){
    auto* o=lv_label_create(r);if(!o)break;
    lv_label_set_long_mode(o,LV_LABEL_LONG_MODE_DOTS);lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);
    unsigned id=0;
    if(local){
      if(i==1)id=PREV;else if(i==2)id=NEXT;else if(i==3)id=EDIT;
      else if(i>=4&&i<=7)id=PRESET+i-4;
      else if(i>=8&&i<=13)id=ADJUST+i-8;
      else if(i==14)id=START;else if(i==15)id=BACK;else if(i==18)id=NAME;
      else if(i==19)id=NAME_PRESET;else if(i==20)id=NAME_OK;else if(i==21)id=NAME_CANCEL;else if(i==22)id=NAME_CLEAR;else if(i==23)id=SCOPE;
      else if(i>=SLOT_BASE&&((i-SLOT_BASE)%SLOT_CHILDREN)>=5&&((i-SLOT_BASE)%SLOT_CHILDREN)<=8)
        id=CONTROL+((i-SLOT_BASE)/SLOT_CHILDREN)*4+(i-SLOT_BASE)%SLOT_CHILDREN-5;
    }else if(ha&&i>=4&&i<8)id=HA+i-4;
    if(id)a->bind_click(o,id);
  }
  if(!local||lv_obj_get_child_count(r)!=LABELS)return;
  auto* input=lv_textarea_create(r);if(!input)return;
  lv_obj_add_flag(input,LV_OBJ_FLAG_HIDDEN);
  lv_textarea_set_one_line(input,true);lv_textarea_set_max_length(input,48);
  lv_textarea_set_placeholder_text(input,"Automatic name");
  auto* keyboard=lv_keyboard_create(r);if(!keyboard)return;
  lv_obj_add_flag(keyboard,LV_OBJ_FLAG_HIDDEN);
  lv_keyboard_set_mode(keyboard,LV_KEYBOARD_MODE_TEXT_LOWER);
  lv_keyboard_set_textarea(keyboard,input);
  // The existing host bind_click routes LV_EVENT_READY from both controls.
  a->bind_click(keyboard,NAME_OK);a->bind_click(input,NAME_OK);
  for(unsigned i=0;i<2;++i){auto* marker=lv_label_create(r);if(!marker)return;
    lv_label_set_text(marker,"");lv_obj_add_flag(marker,LV_OBJ_FLAG_HIDDEN);}
}
struct BoardLayout {
  int m,W,H,px,head,gap,presetH,cols,presetRows,bodyY,bodyH,rows,capacity;
  BoardLayout(int w,int h):m(w>=500?12:6),W(w-2*m),H(h-2*m),px(W>=500?20:14),
    head(W>=500?42:32),gap(W>=500?10:5),presetH(W>=500?58:38),cols(W>=500?2:1),
    presetRows(W>=500?1:2),bodyY(m+head+gap+presetRows*(presetH+gap)),
    bodyH(m+H-bodyY-24),rows(mx(1,mn(3,(bodyH+gap)/(cols==2?146:155)))),
    capacity(mx(1,cols*rows)){}
};
unsigned occupied(unsigned (&indices)[DISPLAY_LIMIT]){
  unsigned count=0;for(unsigned i=0;i<DISPLAY_LIMIT;++i)if(displayTimer(i).mode!=Empty)indices[count++]=i;
  return count;
}
unsigned pageFor(const unsigned* indices,unsigned count,unsigned capacity){
  for(unsigned i=0;i<count;++i)if(indices[i]==focus)return i/capacity;
  return 0;
}
void card(const tactula_native_api* a,lv_obj_t* r,const tactula_native_theme& t,unsigned i,int x,int y,int w,int h,int px,uint32_t now){
  unsigned b=SLOT_BASE+i*SLOT_CHILDREN;const auto& v=displayTimer(i);
  if(v.mode==Empty||w<80||h<80)return;
  int inset=w>=350?12:7,gap=5,inner=w-2*inset;
  bool singleRow=w>=350||(w>=250&&h<160);
  int rh=singleRow?mx(32,mn(48,h/4)):mx(25,mn(38,h/5));
  int head=px+10,foot=rh*(singleRow?1:2)+(singleRow?0:gap);
  int top=y+inset,buttonY=y+h-inset-foot,barY=buttonY-12;
  int timeY=top+head+1,timeH=mx(1,barY-timeY-5);
  label(a,r,b," ",10,t.text,x,y,w,h,true,t.panel);
  char name[80];
  if(i>=LIMIT){auto& m=mirrors[i-LIMIT];snprintf(name,sizeof(name),"%s · %s",v.name,scopeName(m.scope));put(m.paintedKey,sizeof(m.paintedKey),m.key);}
  else if(scopes[i]!=Local)snprintf(name,sizeof(name),"%s · %s",v.name,scopeName(scopes[i]));
  else snprintf(name,sizeof(name),"%s",v.name);
  label(a,r,b+1,name,px,t.title,x+inset,top,inner,head);
  char buf[24];durationText(seconds(v.remaining(now)),buf,sizeof(buf));
  label(a,r,b+2,buf,mn(48,mx(16,timeH-6)),v.mode==Finished?t.ok:t.text,x+inset,timeY,inner,timeH);
  if(i<LIMIT&&painted[b+2])observe(i,now,v.remaining(now)>0);
  if(barY>=timeY+timeH){
    label(a,r,b+3," ",10,t.track,x+inset,barY,inner,6,true,t.track);
    int pw=inner*int(v.progress(now))/100;
    if(pw>0)label(a,r,b+4," ",10,t.button,x+inset,barY,pw,6,true,t.button);
  }
  const int columns=singleRow?4:2,cell=(inner-(columns-1)*gap)/columns;
  auto control=[&](unsigned k,const char* text){
    int col=k%columns,row=k/columns;
    button(a,r,b+5+k,text,t,x+inset+col*(cell+gap),buttonY+row*(rh+gap),cell,rh,mn(px,18));
  };
  if(v.mode==Running||v.mode==Paused){control(0,v.mode==Running?"Pause":"Resume");control(1,"+1 min");}
  else label(a,r,b+9,"Finished",px,t.ok,x+inset,buttonY,singleRow?2*cell+gap:inner,rh);
  control(2,"Restart");control(3,v.mode==Finished?"Clear":"Cancel");
}
void localRender(const tactula_native_api* a,lv_obj_t* r,const tactula_native_theme& t,int w,int h,uint32_t now){
  int m=5,W=w-2*m,H=h-2*m,px=W>=500?20:16,rh=px+12;
  if(W<182||H<245){label(a,r,0,"Enlarge Advanced Timers tile",14,t.muted,m,m,W,H);return;}
  if(lv_obj_get_child_count(r)!=CHILDREN){label(a,r,0,"Timer controls unavailable",14,t.muted,m,m,W,H);return;}
  Editor editor(r);
  if(editor.mode==Naming){
    const int gap=4,footer=m+H-rh,top=m+rh+gap,inputH=px+20,ky=top+inputH+gap;
    label(a,r,0,"Timer name",px,t.title,m,m,W,rh);
    int bw=(W-2*gap)/3;
    button(a,r,21,"Cancel",t,m+2*(bw+gap),footer,W-2*(bw+gap),rh,px-2);
    if(W<210){label(a,r,17,"Enlarge tile to type a name",14,t.muted,m,top,W,rh);return;}
    auto* input=editor.input();auto* keyboard=lv_obj_get_child(r,NAME_KEYBOARD);
    lv_obj_set_pos(input,m,top);lv_obj_set_size(input,W,inputH);
    lv_obj_set_style_bg_color(input,lv_color_hex(t.panel),LV_PART_MAIN);
    lv_obj_set_style_bg_opa(input,LV_OPA_COVER,LV_PART_MAIN);
    lv_obj_set_style_text_color(input,lv_color_hex(t.text),LV_PART_MAIN);
    const auto* font=(const lv_font_t*)a->theme_font(px);
    if(font)lv_obj_set_style_text_font(input,font,LV_PART_MAIN);
    lv_obj_align(keyboard,LV_ALIGN_TOP_LEFT,m,ky);
    lv_obj_set_pos(keyboard,m,ky);lv_obj_set_size(keyboard,W,footer-ky-gap-20);
    const uint32_t accent=a->theme_colour?a->theme_colour(0x48A5FF):t.button;
    lv_obj_set_style_bg_color(keyboard,lv_color_hex(t.panel),LV_PART_MAIN);
    lv_obj_set_style_bg_opa(keyboard,LV_OPA_COVER,LV_PART_MAIN);
    lv_obj_set_style_bg_color(keyboard,lv_color_hex(t.button),LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(keyboard,LV_OPA_COVER,LV_PART_ITEMS);
    lv_obj_set_style_text_color(keyboard,lv_color_hex(t.text),LV_PART_ITEMS);
    lv_obj_set_style_bg_color(keyboard,lv_color_hex(accent),LV_PART_ITEMS|LV_STATE_PRESSED);
    lv_obj_set_style_radius(keyboard,7,LV_PART_ITEMS);
    lv_obj_set_style_bg_color(keyboard,lv_color_hex(t.chip),LV_PART_ITEMS|LV_STATE_CHECKED);
    lv_obj_set_style_text_color(keyboard,lv_color_hex(t.text),LV_PART_ITEMS|LV_STATE_CHECKED);
    if(font)lv_obj_set_style_text_font(keyboard,font,LV_PART_ITEMS);
    lv_obj_remove_flag(input,LV_OBJ_FLAG_HIDDEN);lv_obj_remove_flag(keyboard,LV_OBJ_FLAG_HIDDEN);
    painted[NAME_INPUT]=painted[NAME_KEYBOARD]=true;
    button(a,r,22,"Clear",t,m,footer,bw,rh,px-2);
    button(a,r,20,"Done",t,m+bw+gap,footer,bw,rh,px-2);
    label(a,r,17,status[0]?status:"Blank = automatic name",14,t.muted,m,footer-20,W,18);
    return;
  }
  if(editor.mode==Editing){
    // Group the editor into one centered block rather than stretching a few
    // small controls across the entire display.
    int boxW=mn(W,W>=500?600:W),left=m+(W-boxW)/2;
    int control=mx(28,mn(W>=500?55:38,(H-100)/5)),gap=6;
    int blockH=control*4+gap*3+70,top=m+mx(0,(H-blockH)/2);
    int nameW=boxW*2/3;
    button(a,r,18,editor.name()[0]?editor.name():"Name: Automatic",t,left,top,nameW-4,control,px);
    button(a,r,19,"Preset name",t,left+nameW,top,boxW-nameW,control,px-2);
    const int timeY=top+control+gap;
    char val[24];durationText(editor.seconds,val,sizeof(val));
    label(a,r,16,val,W>=500?40:26,t.text,left,timeY,stateSupported?boxW*2/3:boxW,52);
    if(stateSupported)button(a,r,23,scopeName(editor.scope),t,left+boxW*2/3,timeY,boxW-boxW*2/3,52,px-2);
    const char* plus[]={"+ hour","+ min","+ sec","- hour","- min","- sec"};
    const int y=timeY+52+gap;
    for(unsigned i=0;i<6;++i){int xx=left+int(i%3)*boxW/3;button(a,r,8+i,plus[i],t,xx,y+int(i/3)*(control+gap),boxW/3-4,control,px);}
    int bottom=y+2*(control+gap);
    button(a,r,14,"Start",t,left,bottom,boxW/2-3,control,px);
    button(a,r,15,"Back",t,left+boxW/2+3,bottom,boxW/2-3,control,px);
    label(a,r,17,status,14,t.muted,left,bottom+control+3,boxW,mn(20,m+H-bottom-control-3));return;
  }
  BoardLayout l(w,h);
  unsigned indices[DISPLAY_LIMIT],count=occupied(indices),active=0,owned=0;
  for(unsigned i=0;i<DISPLAY_LIMIT;++i){const auto& v=displayTimer(i);if(v.mode==Running||v.mode==Paused)++active;if(i<LIMIT&&v.mode!=Empty)++owned;}
  unsigned pages=mx(1,(count+l.capacity-1)/l.capacity),page=pageFor(indices,count,l.capacity);
  char title[64];snprintf(title,sizeof(title),"Advanced Timers");
  int nav=pages>1?l.head+3:0;
  label(a,r,0,title,l.px,t.title,l.m+nav,l.m,l.W-2*nav,l.head);
  if(pages>1){button(a,r,1,"<",t,l.m,l.m,l.head,l.head,l.px);button(a,r,2,">",t,l.m+l.W-l.head,l.m,l.head,l.head,l.px);}
  // Empty state: feature the five creation actions in a centered group
  // instead of rendering six empty timer placeholders.
  bool wide=l.cols==2;int quickW=count?l.W:mn(l.W,wide?720:l.W);
  int quickX=l.m+(l.W-quickW)/2;
  int quickY=count?l.m+l.head+l.gap:l.m+mx(l.head+48,(l.H-l.presetRows*(l.presetH+l.gap))/2);
  if(!count)label(a,r,16,"No timers running",wide?28:18,t.muted,quickX,quickY-48,quickW,40);
  int quickCols=wide?5:3,cell=(quickW-(quickCols-1)*l.gap)/quickCols;
  for(unsigned i=0;i<4;++i){
    unsigned sec;char name[49],text[64];preset(a,i,sec,name,sizeof(name));
    if(!strcmp(name,names[i])&&sec==defaultsSeconds[i])snprintf(text,sizeof(text),"%u min",sec/60);
    else if(wide)snprintf(text,sizeof(text),"%.24s · %um",name,sec/60);
    else snprintf(text,sizeof(text),"%.14s\n%um",name,sec/60);
    button(a,r,4+i,text,t,quickX+int(i%quickCols)*(cell+l.gap),quickY+int(i/quickCols)*(l.presetH+l.gap),cell,l.presetH,l.px);
  }
  const int customX=quickX+(wide?4:1)*(cell+l.gap),customY=quickY+(wide?0:l.presetH+l.gap);
  button(a,r,3,"+ Custom",t,customX,customY,quickX+quickW-customX,l.presetH,l.px);
  if(count&&l.bodyH<130){
    label(a,r,16,"Enlarge tile to display timers",14,t.muted,l.m,l.bodyY,l.W,mx(1,l.bodyH));
  }else if(count){
    unsigned offset=page*l.capacity,visible=mn(l.capacity,count-offset);
    int rows=(visible+l.cols-1)/l.cols;
    int ch=mn(wide?256:220,(l.bodyH-(rows-1)*l.gap)/rows),cw=(l.W-(l.cols-1)*l.gap)/l.cols;
    for(unsigned j=0;j<visible;++j){
      int row=j/l.cols,col=j%l.cols;
      int inRow=mn(l.cols,visible-row*l.cols);
      int left=l.m+(l.W-(inRow*cw+(inRow-1)*l.gap))/2;
      card(a,r,t,indices[offset+j],left+col*(cw+l.gap),l.bodyY+row*(ch+l.gap),cw,ch,l.px,now);
    }
  }
  char info[64];if(pages>1)snprintf(info,sizeof(info),"%u active · Page %u/%u",active,page+1,pages);
  else snprintf(info,sizeof(info),"%u active · %u available",active,LIMIT-owned);
  label(a,r,17,status[0]?status:info,14,t.muted,l.m,l.m+l.H-22,l.W,22);
}
void nextRender(const tactula_native_api* a,lv_obj_t* r,const tactula_native_theme& t,int w,int h,uint32_t now){
  const Timer* best=nullptr;
  unsigned active=0,finished=0;
  for(unsigned i=0;i<DISPLAY_LIMIT;++i){const auto& v=displayTimer(i);if(v.mode==Running){++active;if(!best||v.remaining(now)<best->remaining(now))best=&v;}
    else if(v.mode==Paused)++active;else if(v.mode==Finished)++finished;}
  char name[49]="No running timers",value[24]="--:--",info[48];
  if(best){put(name,sizeof(name),best->name);durationText(seconds(best->remaining(now)),value,sizeof(value));}
  snprintf(info,sizeof(info),"%u active · %u finished",active,finished);
  int px=w>=250?20:14, row=mx(1,h/3);
  label(a,r,0,name,px,t.title,2,0,w-4,row);label(a,r,1,value,mn(32,mx(14,row-2)),t.text,2,row,w-4,row);
  label(a,r,2,info,14,t.muted,2,2*row,w-4,h-2*row);
}
bool attribute(const tactula_native_api* a,const char* key,char* out,size_t n){
  auto& x=*a->exchange;put(x.widget,sizeof(x.widget),key);x.entity[0]=0;x.width=0;x.selection_index=0;
  if(a->exchange_call(TACTULA_X_HA_ATTRIBUTE_READ)!=1)return false;
  put(out,n,x.value);return true;
}
void haRender(const tactula_native_api* a,lv_obj_t* r,const tactula_native_theme& t,int w,int h,const char* entity){
  auto& x=*a->exchange;int m=5,W=w-10,H=h-10,px=W>=350?20:16,rh=px+12;
  if(W<100||H<100){label(a,r,0,"Enlarge HA timer",14,t.muted,m,m,W,H);return;}
  if(strncmp(entity,"timer.",6)){label(a,r,0,"Choose a timer entity",px,t.muted,m,m,W,H);return;}
  put(x.entity,sizeof(x.entity),entity);
  int rc=a->exchange_call(TACTULA_X_HA_STATE);
  if(rc){label(a,r,0,rc==1?"Loading timer":"Timer unavailable",px,t.muted,m,m,W,H);return;}
  char name[49],state[24];put(name,sizeof(name),x.title[0]?x.title:entity+6);put(state,sizeof(state),x.value);
  label(a,r,0,name,px,t.title,m,m,W,rh);
  int remaining=-1;
  if(!strcmp(state,"active")){
    char stamp[64];if(attribute(a,"finishes_at",stamp,sizeof(stamp))){
      auto finish=parseStamp(stamp);put(x.entity,sizeof(x.entity),"utc");
      if(finish>=0&&!a->exchange_call(TACTULA_X_TIME)){
        char current[32];snprintf(current,sizeof(current),"%.10sT%.8sZ",x.value,x.secondary);
        auto cur=parseStamp(current);if(cur>=0&&finish-cur<36000000)remaining=finish>cur?int(finish-cur):0;
      }
    }
  }else if(!strcmp(state,"paused")||!strcmp(state,"idle")){
    char rem[32];if(attribute(a,!strcmp(state,"paused")?"remaining":"duration",rem,sizeof(rem)))remaining=parseDuration(rem);
  }
  char value[24]="--:--";if(remaining>=0)durationText(unsigned(remaining),value,sizeof(value));
  label(a,r,1,value,px+10,t.text,m,m+rh,W,rh+8);
  label(a,r,2,state,px,t.muted,m,m+2*rh+8,W,rh);
  if(H<4*rh+12)return;
  int y=m+H-rh,half=(W-4)/2;
  if(!strcmp(state,"active")||!strcmp(state,"paused")){
    button(a,r,!strcmp(state,"active")?4:6,!strcmp(state,"active")?"Pause":"Resume",t,m,y,half,rh,px-2);
    button(a,r,5,"Cancel",t,m+half+4,y,W-half-4,rh,px-2);
  }else if(!strcmp(state,"idle"))button(a,r,6,"Start",t,m,y,W,rh,px);
}
void render(const tactula_native_api* a,uint32_t now){
  auto* r=(lv_obj_t*)a->render_parent;if(!r)return;
  auto& x=*a->exchange;bool local=!strcmp(x.widget,"local"),ha=!strcmp(x.widget,"ha_timer");
  char entity[64];put(entity,sizeof(entity),x.selection);
  if(a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT)create(a,r,local,ha);
  memset(painted,0,sizeof(painted));
  tactula_native_theme t{};t.size=sizeof(t);
  if(!a->theme_get(&t)){
    // Rendering may observe expiry before the next background tick. Update
    // local timer state to paint Finished/00:00:00; emit only from tick/action.
    if(!ha)for(auto& v:slots)v.update(now);
    if(local)localRender(a,r,t,a->render_width,a->render_height,now);
    else if(ha)haRender(a,r,t,a->render_width,a->render_height,entity);
    else nextRender(a,r,t,a->render_width,a->render_height,now);
  }
  for(unsigned i=0;i<lv_obj_get_child_count(r);++i)if(i>=CHILDREN||!painted[i])hide(r,i);
  a->exchange_call(TACTULA_X_RENDER_DONE);
}
void action(const tactula_native_api* a,uint32_t now){
  auto& x=*a->exchange;unsigned id=a->action_id;
  if(!strcmp(x.widget,"ha_timer")){
    char entity[64];put(entity,sizeof(entity),x.selection);
    if(strncmp(entity,"timer.",6)||id<HA||id>HA+2)return;
    put(x.entity,sizeof(x.entity),entity);if(a->exchange_call(TACTULA_X_HA_STATE))return;
    const char* service=nullptr;
    if(id==HA&&!strcmp(x.value,"active"))service="pause";
    else if(id==HA+2&&(!strcmp(x.value,"paused")||!strcmp(x.value,"idle")))service="start";
    else if(id==HA+1&&(!strcmp(x.value,"active")||!strcmp(x.value,"paused")))service="cancel";
    if(service){put(x.module,sizeof(x.module),"timer");put(x.widget,sizeof(x.widget),service);put(x.value,sizeof(x.value),"{}");
      if(a->exchange_call(TACTULA_X_HA_SERVICE)){put(x.widget,sizeof(x.widget),"ha_error");put(x.title,sizeof(x.title),"Timer unavailable");put(x.value,sizeof(x.value),"Home Assistant rejected the timer request.");put(x.entity,sizeof(x.entity),"warning");x.secondary[0]=0;x.has_progress=0;a->exchange_call(TACTULA_X_NOTIFICATION);}}
    return;
  }
  if(strcmp(x.widget,"local"))return;
  auto* root=(lv_obj_t*)a->render_parent;
  if(!root||lv_obj_get_child_count(root)!=CHILDREN)return;
  // Notification delivery reuses exchange fields, so capture the action first.
  tick(a,now);status[0]=0;
  Editor editor(root);
  if(editor.mode==Naming){
    if(id==NAME_CANCEL){lv_textarea_set_text(editor.input(),editor.name());editor.mode=Editing;}
    else if(id==NAME_CLEAR&&!lv_obj_has_flag(editor.input(),LV_OBJ_FLAG_HIDDEN))lv_textarea_set_text(editor.input(),"");
    else if(id==NAME_OK&&!lv_obj_has_flag(editor.input(),LV_OBJ_FLAG_HIDDEN)){
      char name[49];
      if(normalizeName(lv_textarea_get_text(editor.input()),name)){editor.setName(name);editor.mode=Editing;}
      else put(status,sizeof(status),"Name must be at most 48 bytes");
    }
    editor.save();return;
  }
  if(editor.mode==Editing){
    if(id==NAME){lv_textarea_set_text(editor.input(),editor.name());editor.mode=Naming;}
    else if(id==NAME_PRESET){
      char name[49];editor.choice=(editor.choice+1)%5;
      if(editor.choice==0)defaultName(a,editor);else{unsigned ignored;preset(a,editor.choice-1,ignored,name,sizeof(name));editor.setName(name);}
    }else if(id==BACK){editor.mode=Browsing;editor.setName("");}
    else if(id>=ADJUST&&id<ADJUST+6){
      const int steps[]={3600,60,1,-3600,-60,-1};
      editor.seconds=mx(1,mn(MAX_SECONDS,int(editor.seconds)+steps[id-ADJUST]));customSeconds=editor.seconds;
    }else if(id==SCOPE&&stateSupported){editor.scope=Scope((unsigned(editor.scope)+1)%3);}
    else if(id==START){
      start(now,editor.seconds,editor.name(),editor.scope);
      if(!status[0]){editor.mode=Browsing;editor.setName("");}
    }
    editor.save();return;
  }
  if(id==PREV||id==NEXT){
    BoardLayout l(a->render_width,a->render_height);unsigned indices[DISPLAY_LIMIT],count=occupied(indices);
    unsigned pages=mx(1,(count+l.capacity-1)/l.capacity);
    if(count&&pages>1){unsigned page=pageFor(indices,count,l.capacity);
      page=(page+pages+(id==PREV?pages-1:1))%pages;focus=indices[page*l.capacity];}
  }
  else if(id==EDIT){
    defaultName(a,editor);editor.choice=0;editor.seconds=customSeconds;editor.scope=defaultScope(a);editor.mode=Editing;
  }
  else if(id>=PRESET&&id<PRESET+4){unsigned sec;char name[49];preset(a,id-PRESET,sec,name,sizeof(name));start(now,sec,name,defaultScope(a));}
  else if(id>=CONTROL&&id<CONTROL+LIMIT*4){
    auto& v=slots[(id-CONTROL)/4];switch((id-CONTROL)%4){case 0:v.toggle(now);break;case 1:v.addMinute(now);break;case 2:if(v.mode!=Empty){v.restart(now);runIds[(id-CONTROL)/4]=++sequence;}break;case 3:v=Timer{};break;}
  }
  else if(id>=CONTROL+LIMIT*4&&id<CONTROL+DISPLAY_LIMIT*4){
    auto& m=mirrors[(id-CONTROL)/4-LIMIT];const unsigned action=(id-CONTROL)%4;
    if(m.timer.mode!=Empty&&m.key[0]&&!strcmp(m.key,m.paintedKey)){
      const char* op=action==0?(m.timer.mode==Running?"pause_id":"resume_id"):action==1?"add_seconds_id":action==2?"restart_id":"cancel_id";
      put(x.widget,sizeof(x.widget),"mirror-action");put(x.value,sizeof(x.value),m.key);put(x.secondary,sizeof(x.secondary),op);x.width=action==1?60:0;
      if(a->exchange_call(TACTULA_X_MQTT_STATE))put(status,sizeof(status),"Shared timer unavailable");
      else put(status,sizeof(status),"Request sent to timer owner");
    }
  }
  editor.save();
}
void reg(const tactula_native_api* a,const char* key,const char* name,unsigned w,unsigned h){
  auto& x=*a->exchange;put(x.module,sizeof(x.module),"advanced-timers");put(x.widget,sizeof(x.widget),key);
  put(x.title,sizeof(x.title),name);put(x.icon,sizeof(x.icon),"mdi:timer-outline");x.width=w;x.height=h;x.has_progress=0;
  if(!a->exchange_call(TACTULA_X_REGISTER)&&!a->exchange_call(TACTULA_X_RENDER_PERSISTENT)){x.width=!strcmp(key,"ha_timer")?1000:LOCAL_FRAME_MS;a->exchange_call(TACTULA_X_RENDER_INTERVAL);}
}
void field(const tactula_native_api* a,const char* key,const char* title,const char* kind,const char* value,unsigned lo=0,unsigned hi=0){
  auto& x=*a->exchange;put(x.widget,sizeof(x.widget),key);put(x.title,sizeof(x.title),title);put(x.entity,sizeof(x.entity),kind);put(x.value,sizeof(x.value),value);
  x.secondary[0]=0;x.width=lo;x.height=hi;x.has_progress=0;a->exchange_call(TACTULA_X_FIELD);
}
void init(const tactula_native_api* a){
  for(auto& v:slots)v=Timer{};for(auto& m:mirrors)m=Mirror{};for(auto& sc:scopes)sc=Local;
  for(auto& d:display)d=DisplayObservation{};
  focus=sequence=0;customSeconds=300;status[0]=0;
  auto& x=*a->exchange;
  put(x.entity,sizeof(x.entity),"capabilities");x.width=0;
  const uint32_t caps=!a->exchange_call(TACTULA_X_DEVICE_INFO)?x.width:0;
  soundSupported=(caps&TACTULA_CAP_NOTIFICATION_SOUND)!=0;
  outputSupported=(caps&TACTULA_CAP_NOTIFICATION_OUTPUT)!=0;
  repeatSupported=(caps&TACTULA_CAP_NOTIFICATION_REPEAT)!=0;
  globalSupported=(caps&TACTULA_CAP_GLOBAL_STATUS)!=0;
  mqttSupported=(caps&TACTULA_CAP_MQTT_COMMAND)&&!a->exchange_call(TACTULA_X_MQTT_COMMAND);
  stateSupported=(caps&TACTULA_CAP_MQTT_STATE)&&!a->exchange_call(TACTULA_X_MQTT_STATE);
  stateInstance=stateSupported?x.width:0;stateAck[0]=0;stateAckOk=false;stateAckRun=0;
  put(x.entity,sizeof(x.entity),"timer");put(x.title,sizeof(x.title),"Select Home Assistant timer");x.width=8;bool ha=!a->exchange_call(TACTULA_X_SETTING_ENTITY);
  const char* attributes[]={"duration","remaining","finishes_at"}; if(ha)for(auto key:attributes){put(x.widget,sizeof(x.widget),key);x.entity[0]=0;x.width=0;x.progress=64;a->exchange_call(TACTULA_X_HA_ATTRIBUTE_REGISTER);}
  put(x.entity,sizeof(x.entity),"configuration");put(x.title,sizeof(x.title),"Advanced Timers");a->exchange_call(TACTULA_X_MENU);
  put(x.widget,sizeof(x.widget),"presets");put(x.title,sizeof(x.title),"Local timer presets");put(x.value,sizeof(x.value),"Set names and durations. No Home Assistant connection is required.");a->exchange_call(TACTULA_X_CARD);
  for(unsigned i=0;i<4;++i){char key[24],title[32];snprintf(key,sizeof(key),"preset%u_name",i+1);snprintf(title,sizeof(title),"Preset %u name",i+1);field(a,key,title,"text",names[i]);
    snprintf(key,sizeof(key),"preset%u_minutes",i+1);snprintf(title,sizeof(title),"Preset %u minutes",i+1);field(a,key,title,"number",defaults[i],1,1439);}
  field(a,"custom_name","Default custom timer name","text","");
  if(globalSupported)field(a,"global_indicator","Show active timers in top bar","checkbox","1");
  if(soundSupported){
    put(x.widget,sizeof(x.widget),"completion");put(x.title,sizeof(x.title),"Timer completion sound");
    put(x.value,sizeof(x.value),outputSupported?"Choose a sound and output. Global audio and night settings still apply.":"Uses your configured notification outputs and night settings.");a->exchange_call(TACTULA_X_CARD);
    field(a,"finished_sound","Timer finished sound","sound","");
    if(repeatSupported){
      field(a,"finished_repeat","Repeat sound until dismissed","checkbox","1");
      field(a,"finished_repeat_duration","Sound length if unknown (seconds)","number","10",0,600);
    }
    if(outputSupported){
      put(x.widget,sizeof(x.widget),"finished_output");put(x.title,sizeof(x.title),"Timer sound output");
      put(x.entity,sizeof(x.entity),"select");put(x.value,sizeof(x.value),"Use notification settings");
      put(x.secondary,sizeof(x.secondary),(caps&TACTULA_CAP_LOCAL_SOUND_OUTPUT)?"Use notification settings|Tactula speaker|Home Assistant player|Both|Silent":"Use notification settings|Home Assistant player|Silent");
      x.width=x.height=x.has_progress=0;a->exchange_call(TACTULA_X_FIELD);
      field(a,"finished_player","Home Assistant media player","media_player","");
    }
  }
  if(mqttSupported){
    put(x.widget,sizeof(x.widget),"remote");put(x.title,sizeof(x.title),"Remote timer control");
    put(x.value,sizeof(x.value),"Start and control local timers from your configured MQTT broker or Home Assistant automations.");a->exchange_call(TACTULA_X_CARD);
    field(a,"mqtt_enabled","Allow MQTT timer control","checkbox","1");
    if(stateSupported){
      put(x.widget,sizeof(x.widget),"timer_scope");put(x.title,sizeof(x.title),"Default timer scope");put(x.entity,sizeof(x.entity),"select");
      put(x.value,sizeof(x.value),"room");put(x.secondary,sizeof(x.secondary),"local|room|global");x.width=x.height=x.has_progress=0;a->exchange_call(TACTULA_X_FIELD);
      field(a,"room_primary","Primary display for Home Assistant room","checkbox","0");
      field(a,"mirror_enabled","Display shared room and global timers","checkbox","1");
    }
  }
  if(ha){
    put(x.widget,sizeof(x.widget),"home_assistant");put(x.title,sizeof(x.title),"Home Assistant timer (optional)");
    put(x.value,sizeof(x.value),"Only used by Home Assistant Timer widgets. Local timers run independently.");a->exchange_call(TACTULA_X_CARD);
    put(x.widget,sizeof(x.widget),"default_timer");put(x.title,sizeof(x.title),"Select Home Assistant timer");
    put(x.entity,sizeof(x.entity),"ha_entity");put(x.secondary,sizeof(x.secondary),"timer");x.value[0]=0;x.width=x.height=x.has_progress=0;
    if(!a->exchange_call(TACTULA_X_FIELD)){put(x.widget,sizeof(x.widget),"default_timer");x.entity[0]=0;a->exchange_call(TACTULA_X_ENTITY_POLICY);}
  }
  reg(a,"local","Advanced Timers",4,4);
  if(globalSupported){put(x.widget,sizeof(x.widget),"local");globalSupported=!a->exchange_call(TACTULA_X_GLOBAL_STATUS);}
  reg(a,"next","Next Timer",2,1);if(ha)reg(a,"ha_timer","Home Assistant Timer",2,2);
}
}
extern "C" void app_main(int argc,char** argv){
  if(argc!=1||!argv||!argv[0])return;
  auto* a=(const tactula_native_api*)argv[0];if(a->abi!=TACTULA_NATIVE_ABI||a->size<sizeof(*a)||!a->exchange||!a->exchange_call||!a->theme_get||!a->theme_font||!a->bind_click)return;
  uint32_t now=millis();
  if(a->event==TACTULA_NATIVE_START)init(a);
  else if(a->event==TACTULA_NATIVE_TICK){tick(a,now);remoteCommands(a,now);readMirrors(a,now);publishGlobal(a,now);publishState(a,now);}
  else if(a->event==TACTULA_NATIVE_RENDER)render(a,now);
  else if(a->event==TACTULA_NATIVE_ACTION){action(a,now);publishGlobal(a,now);}
  else if(a->event==TACTULA_NATIVE_STOP){for(auto& v:slots)v=Timer{};}
}




