// Tactula climate extension. Port of the original inline thermostat layout
// and HA setpoint/mode logic from src/deck_ui_climate.cpp (MIT).
// The host owns subscriptions, theme fonts, LVGL lifetimes and action callbacks.
#include "tactula_module_sdk.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <lvgl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
constexpr unsigned MODES=7, MAX_ENTITIES=16;
constexpr uint32_t MINUS=1, PLUS=2, MODE_BASE=10, DIAL_BASE=100, SETTLE_MS=5000;
const char* const modeIds[MODES]={"off","heat","cool","heat_cool","auto","dry","fan_only"};
const char* const modeLabels[MODES]={"Off","Heat","Cool","Heat/Cool","Auto","Dry","Fan"};
enum Child {ARC,TITLE,VALUE,INFO,CHILD_MINUS,CHILD_PLUS,FIRST_MODE};
constexpr unsigned DP=FIRST_MODE+MODES, MP=DP+1, CC=DP+2, CV=DP+3, SC=DP+4, SV=DP+5;
struct Snapshot {
  bool available=false,pending=false,configured=false;
  char name[49]{},state[24]{},action[49]{},modes[65]{},unit[24]{};
  float target=NAN,current=NAN,low=NAN,high=NAN,min=NAN,max=NAN,step=NAN;
};
struct Pending {
  char entity[64]{},mode[24]{};
  float low=NAN,high=NAN;
  uint32_t at=0;
};
// A runtime-owned table avoids a linker-generated one-past-section address.
Pending* pending=nullptr;
int mn(int a,int b){return a<b?a:b;}
int mx(int a,int b){return a>b?a:b;}
int clampi(int x,int lo,int hi){return mx(lo,mn(hi,x));}
float clampf(float x,float lo,float hi){return x<lo?lo:x>hi?hi:x;}
bool eq(const char* a,const char* b){return strcmp(a,b)==0;}
void put(char* d,size_t n,const char* s){strlcpy(d,s,n);}
bool known(float v){return isfinite(v);}
const lv_font_t* font(const tactula_native_api* a,unsigned px){return (const lv_font_t*)a->theme_font(px);}
int line(const lv_font_t* f){return f?lv_font_get_line_height(f):14;}
lv_obj_t* child(lv_obj_t* p,unsigned i){return lv_obj_get_child(p,i);}
void visible(lv_obj_t* o,bool show){if(show)lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);else lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);}
void text(lv_obj_t* o,const char* s){if(!eq(lv_label_get_text(o),s))lv_label_set_text(o,s);}
void pos(lv_obj_t* o,int x,int y,int w,int h){lv_obj_set_pos(o,x,y);lv_obj_set_size(o,mx(1,w),mx(1,h));}
lv_obj_t* label(lv_obj_t* p){auto* o=lv_label_create(p);lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE);lv_label_set_long_mode(o,LV_LABEL_LONG_MODE_DOTS);return o;}
void layoutLabel(lv_obj_t* o,const lv_font_t* f,int x,int y,int w,int h,uint32_t rgb,lv_text_align_t align){
  if(f)lv_obj_set_style_text_font(o,f,0);
  lv_obj_set_style_text_color(o,lv_color_hex(rgb),0);
  lv_obj_set_style_text_align(o,align,0);pos(o,x,y,w,h);
}
void readOption(const tactula_native_api* a,const char* key,char* value,size_t n,const char* initial){
 auto& x=*a->exchange;put(x.entity,sizeof(x.entity),key);
 put(value,n,a->exchange_call(TACTULA_X_WIDGET_OPTION_READ)==0?x.value:initial);
}
void option(const tactula_native_api* a,const char* key,const char* name,const char* values,const char* initial){
 auto& x=*a->exchange;put(x.entity,sizeof(x.entity),key);put(x.title,sizeof(x.title),name);
 put(x.secondary,sizeof(x.secondary),values);put(x.value,sizeof(x.value),initial);
 a->exchange_call(TACTULA_X_WIDGET_OPTION);
}
bool readState(const tactula_native_api* a,Snapshot& s){
 auto& x=*a->exchange;
 if(strncmp(x.selection,"climate.",8)||!x.selection[8])return false;
 s.configured=true;put(x.entity,sizeof(x.entity),x.selection);
 const int rc=a->exchange_call(TACTULA_X_HA_STATE);
 if(rc){s.pending=rc==1;return false;}
 put(s.name,sizeof(s.name),x.title[0]?x.title:x.selection);
 put(s.state,sizeof(s.state),x.value);put(s.action,sizeof(s.action),x.secondary_title);
 put(s.modes,sizeof(s.modes),x.icon);put(s.unit,sizeof(s.unit),x.unit);
 float* values[]={&s.target,&s.current,&s.low,&s.high,&s.min,&s.max,&s.step};
 const char* p=x.secondary;
 for(unsigned i=0;i<7;++i){
   char* end=nullptr;*values[i]=strtof(p,&end);
   if(end==p||(i<6&&*end!=',')||(i==6&&*end))return false;
   p=end+(i<6?1:0);
 }
 s.available=true;return true;
}
bool range(const Snapshot& s){return eq(s.state,"heat_cool")&&known(s.low)&&known(s.high)&&s.low<=s.high;}
float step(const Snapshot& s){return known(s.step)&&s.step>0?s.step:0.5f;}
bool canAdjust(const Snapshot& s){return s.available&&!eq(s.state,"off")&&(range(s)||known(s.target));}
float minTemp(const Snapshot& s){return known(s.min)?s.min:5.0f;}
float maxTemp(const Snapshot& s){return known(s.max)?s.max:35.0f;}
float dialTarget(const Snapshot& s,int position,float low,float high){
 const float lo=minTemp(s),hi=maxTemp(s),width=range(s)&&known(high)&&known(low)?high-low:0;
 const float v=lo+(hi-lo)*clampi(position,0,1000)/1000.0f;
 return clampf((float)lroundf(v/step(s))*step(s),lo,hi-width);
}
bool modeSupported(const Snapshot& s,unsigned i){
 const char* p=s.modes;
 while(*p){const char* e=strchr(p,',');size_t n=e?size_t(e-p):strlen(p);
   if(strlen(modeIds[i])==n&&!strncmp(p,modeIds[i],n))return true;
   if(!e)break;p=e+1;
 }return false;
}
const char* word(const char* s){
 for(unsigned i=0;i<MODES;++i)if(eq(s,modeIds[i]))return modeLabels[i];
 if(eq(s,"heating"))return "Heating";if(eq(s,"cooling"))return "Cooling";
 if(eq(s,"idle"))return "Idle";if(eq(s,"fan"))return "Fan";if(eq(s,"drying"))return "Drying";
 return s;
}
Pending* findPending(const char* id,bool create){
 Pending* free=nullptr;
 if(!pending)return nullptr;
 for(unsigned i=0;i<MAX_ENTITIES;++i){
   auto& p=pending[i];
   if(p.entity[0]&&eq(p.entity,id))return &p;
   if(!free&&(!p.entity[0]||millis()-p.at>=SETTLE_MS))free=&p;
 }
 if(!create||!free)return nullptr;*free=Pending{};put(free->entity,sizeof(free->entity),id);return free;
}
Pending* activePending(const char* id,const Snapshot& s){
 auto* p=findPending(id,false);if(!p)return nullptr;
 if(!s.available||millis()-p->at>=SETTLE_MS){*p=Pending{};return nullptr;}
 if(p->mode[0]&&eq(p->mode,s.state)){*p=Pending{};return nullptr;}
 if(known(p->low)){
   if(eq(s.state,"off")||known(p->high)!=range(s)){*p=Pending{};return nullptr;}
   float actual=range(s)?s.low:s.target,tol=step(s)*0.5f+0.001f;
   if(known(actual)&&fabsf(actual-p->low)<tol&&(!known(p->high)||fabsf(s.high-p->high)<tol)){
     *p=Pending{};return nullptr;
   }
 }
 return p;
}
bool send(const tactula_native_api* a,const char* entity,const char* service,const char* json,bool defer=false){
 auto& x=*a->exchange;
 put(x.widget,sizeof(x.widget),"refresh_after_command");
 const bool refresh=a->exchange_call(TACTULA_X_FIELD_READ)==0&&eq(x.value,"1");
 put(x.module,sizeof(x.module),"climate");
 put(x.widget,sizeof(x.widget),service);put(x.entity,sizeof(x.entity),entity);put(x.value,sizeof(x.value),json);
 if(refresh){
   x.width=defer?700:0;x.height=5000;
   put(x.secondary,sizeof(x.secondary),defer?"":"set_temperature");
   return a->exchange_call(TACTULA_X_HA_SERVICE_REFRESH)==0;
 }
 // The original thermostat sends the last adjustment after 700 ms of inactivity.
 // Host-owned queue retains the accepted command even if the popup closes.
 if(defer){x.width=700;return a->exchange_call(TACTULA_X_HA_SERVICE_DEFERRED)==0;}
 // Selecting a mode supersedes an unsent setpoint, matching the v2 popup.
 put(x.secondary,sizeof(x.secondary),"set_temperature");
 return a->exchange_call(TACTULA_X_HA_SERVICE_SUPERSEDE)==0;
}
void action(const tactula_native_api* a){
 Snapshot s;if(!readState(a,s))return;
 char entity[64];put(entity,sizeof(entity),a->exchange->selection);
 const uint32_t id=a->action_id;
 if(id>=MODE_BASE&&id<MODE_BASE+MODES){
   unsigned i=id-MODE_BASE;if(!modeSupported(s,i))return;
   char body[64];snprintf(body,sizeof(body),"{\"hvac_mode\":\"%s\"}",modeIds[i]);
   if(send(a,entity,"set_hvac_mode",body)){
     if(auto* p=findPending(entity,true)){p->low=p->high=NAN;put(p->mode,sizeof(p->mode),modeIds[i]);p->at=millis();}
   }
   return;
 }
 const bool dial=id>=DIAL_BASE&&id<=DIAL_BASE+1000;
 if((id!=MINUS&&id!=PLUS&&!dial)||!canAdjust(s))return;
 auto* old=activePending(entity,s);if(old&&old->mode[0])return;
 const float base=old&&known(old->low)?old->low:range(s)?s.low:s.target;
 const float hi0=old&&known(old->high)?old->high:s.high;
 const float delta=id==PLUS?step(s):-step(s);
 const float lo=minTemp(s),hi=maxTemp(s);if(hi<=lo)return;
 float desired=dial?dialTarget(s,id-DIAL_BASE,base,hi0):(float)lroundf((base+delta)/step(s))*step(s);
 float upper=NAN;char body[100];
 if(range(s)){
   upper=(float)lroundf((hi0+desired-base)/step(s))*step(s);
   if(desired<lo||upper>hi||upper<desired)return;
   snprintf(body,sizeof(body),"{\"target_temp_low\":%.4g,\"target_temp_high\":%.4g}",(double)desired,(double)upper);
 }else{
   desired=clampf(desired,lo,hi);snprintf(body,sizeof(body),"{\"temperature\":%.4g}",(double)desired);
 }
 if(fabsf(desired-base)<0.001f)return;
 if(send(a,entity,"set_temperature",body,true)){
   if(auto* p=findPending(entity,true)){p->low=desired;p->high=upper;p->mode[0]=0;p->at=millis();}
 }
}
lv_obj_t* button(const tactula_native_api* a,lv_obj_t* p,const char* value,unsigned id){
 auto* b=lv_obj_create(p);lv_obj_remove_style_all(b);lv_obj_remove_flag(b,LV_OBJ_FLAG_SCROLLABLE);
 auto* l=label(b);lv_label_set_text(l,value);
 if(a->bind_click(b,id))return nullptr;
 return b;
}
bool create(const tactula_native_api* a,lv_obj_t* root,bool detail){
 lv_obj_set_layout(root,LV_LAYOUT_NONE);
 auto* arc=lv_arc_create(root);lv_obj_remove_flag(arc,(lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_SCROLLABLE));
 lv_arc_set_bg_angles(arc,135,45);
 auto& x=*a->exchange;x.width=ARC;x.height=DIAL_BASE;
 const bool bound=a->exchange_call(TACTULA_X_BIND_ARC)==0;
 lv_obj_set_style_bg_opa(arc,bound?LV_OPA_COVER:LV_OPA_TRANSP,LV_PART_KNOB);
 label(root);label(root);label(root);
 if(!button(a,root,LV_SYMBOL_MINUS,MINUS)||!button(a,root,LV_SYMBOL_PLUS,PLUS))return false;
 for(unsigned i=0;i<MODES;++i)if(!button(a,root,modeLabels[i],MODE_BASE+i))return false;
 if(detail){
   for(unsigned i=0;i<2;++i){
     auto* panel=lv_obj_create(root);lv_obj_remove_style_all(panel);
     lv_obj_remove_flag(panel,static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_SCROLLABLE));
   }
   label(root);label(root);label(root);label(root);
 }
 return true;
}
void styleButton(const tactula_native_api* a,lv_obj_t* b,int x,int y,int w,int h,
                 const tactula_native_theme& t,uint32_t accent,bool selected,bool enabled,bool round,unsigned px){
 pos(b,x,y,w,h);
 lv_obj_set_style_bg_opa(b,enabled?LV_OPA_COVER:LV_OPA_40,0);
 lv_obj_set_style_bg_color(b,lv_color_hex(selected?accent:t.button),0);
 lv_obj_set_style_bg_color(b,lv_color_hex(accent),LV_STATE_PRESSED);
 lv_obj_set_style_radius(b,round?LV_RADIUS_CIRCLE:10,0);
 if(t.flags&TACTULA_THEME_MODERN){
   lv_obj_set_style_border_width(b,1,0);lv_obj_set_style_border_color(b,lv_color_hex(t.border),0);
 }
 if(enabled)lv_obj_add_flag(b,LV_OBJ_FLAG_CLICKABLE);else lv_obj_remove_flag(b,LV_OBJ_FLAG_CLICKABLE);
 auto* l=child(b,0);const auto* f=font(a,px);if(f)lv_obj_set_style_text_font(l,f,0);
 lv_obj_set_style_text_color(l,lv_color_hex(selected?t.text_on:t.text),0);
 lv_obj_set_style_text_opa(l,enabled?LV_OPA_COVER:LV_OPA_40,0);
 lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);lv_obj_set_width(l,mx(1,w-4));lv_obj_center(l);
}
void formatTemp(char* out,size_t n,float v){if(known(v))snprintf(out,n,"%.4g°",(double)v);else put(out,n,"--");}
void detailPanel(lv_obj_t* panel,int x,int y,int w,int h,const tactula_native_theme& t,int radius){
 pos(panel,x,y,w,h);
 lv_obj_set_style_bg_opa(panel,LV_OPA_TRANSP,0);
 lv_obj_set_style_border_width(panel,1,0);
 lv_obj_set_style_border_color(panel,lv_color_hex(t.border),0);
 lv_obj_set_style_radius(panel,radius,0);
}
void renderDetail(const tactula_native_api* a,lv_obj_t* root,const Snapshot& s,
 const tactula_native_theme& t,uint32_t accent,uint32_t infoColour,
 const char* val,const Pending* p,float low,bool adjustable,bool dragSupported,bool dragging){
 const int w=a->render_width,h=a->render_height;
 const bool large=w>=650&&h>=420,wide=w>=370&&w>h;
 const int gap=large?24:8,header=large?80:40;
 const uint32_t tint=eq(s.action,"heating")?0xffb56b:eq(s.action,"cooling")?0x75bfff:0x709dcb;
 const uint32_t dialTint=(t.flags&TACTULA_THEME_MODERN)?tint:t.ok;
 unsigned count=0;for(unsigned i=0;i<MODES;++i)if(modeSupported(s,i))++count;
 const int cols=count?mn((int)count,mx(1,w/(large?92:60))):1;
 const int rows=count?((int)count+cols-1)/cols:0;
 const int modeH=large?80:40,modeGap=large?14:6;
 const int modeArea=rows?rows*modeH+(rows-1)*modeGap+gap:0;
 const int contentH=mx(1,h-header-modeArea-gap);
 const int dialPanelW=wide?(large?(w-gap)/2:(w-gap)*60/100):w;
 const int metricsX=dialPanelW+gap,metricsW=w-metricsX;
 const int metricsH=wide?(large?contentH:mn(contentH,148)):0;
 const int metricsY=header+(contentH-metricsH)/2;
 auto* dialPanel=child(root,DP);auto* metricPanel=child(root,MP);
 visible(dialPanel,wide);visible(metricPanel,wide);
 if(wide){detailPanel(dialPanel,0,header,dialPanelW,contentH,t,large?30:22);
   detailPanel(metricPanel,metricsX,metricsY,metricsW,metricsH,t,large?30:22);}
 for(unsigned i=CC;i<=SV;++i)visible(child(root,i),wide);
 const auto* captionFont=font(a,large?20:12);
 const auto* readingFont=font(a,large?40:28);
 const auto* statusFont=font(a,large?28:20);
 if(wide){
   char reading[32];
   if(known(s.current))snprintf(reading,sizeof(reading),"%.4g%s",(double)s.current,s.unit[0]?s.unit:"°C");
   else put(reading,sizeof(reading),"--");
   const int firstH=line(captionFont)+4+line(readingFont),secondH=line(captionFont)+4+line(statusFont);
   const int y1=metricsY+metricsH/4-firstH/2,y2=metricsY+metricsH*3/4-secondH/2;
   const int inset=8,mw=mx(1,metricsW-2*inset);
   auto* cc=child(root,CC);auto* cv=child(root,CV);auto* sc=child(root,SC);auto* sv=child(root,SV);
   text(cc,large?"Current temperature":"Current temp");text(cv,reading);
   text(sc,large?"Heating / cooling status":"Heating status");text(sv,s.available?(s.action[0]?word(s.action):word(s.state)):!s.configured?"Select entity":s.pending?"Loading...":"Unavailable");
   layoutLabel(cc,captionFont,metricsX+inset,y1,mw,line(captionFont),t.muted,LV_TEXT_ALIGN_CENTER);
   layoutLabel(cv,readingFont,metricsX+inset,y1+line(captionFont)+4,mw,line(readingFont),t.text,LV_TEXT_ALIGN_CENTER);
   layoutLabel(sc,captionFont,metricsX+inset,y2,mw,line(captionFont),t.muted,LV_TEXT_ALIGN_CENTER);
   layoutLabel(sv,statusFont,metricsX+inset,y2+line(captionFont)+4,mw,line(statusFont),(t.flags&TACTULA_THEME_MODERN)?tint:infoColour,LV_TEXT_ALIGN_CENTER);
 }
 const int d=mx(1,mn(mn(dialPanelW-2*gap,contentH-2*gap),large?400:220));
 const int cx=dialPanelW/2,y=header+(contentH-d)/2;
 auto* arc=child(root,ARC);visible(arc,true);pos(arc,cx-d/2,y,d,d);
 if(adjustable&&dragSupported)lv_obj_add_flag(arc,LV_OBJ_FLAG_CLICKABLE);
 else lv_obj_remove_flag(arc,LV_OBJ_FLAG_CLICKABLE);
 const int stroke=mx(6,d/18);
 lv_obj_set_style_arc_width(arc,stroke,LV_PART_MAIN);lv_obj_set_style_arc_width(arc,stroke,LV_PART_INDICATOR);
 lv_obj_set_style_arc_rounded(arc,true,LV_PART_MAIN);lv_obj_set_style_arc_rounded(arc,true,LV_PART_INDICATOR);
 lv_obj_set_style_arc_color(arc,lv_color_hex(t.track),LV_PART_MAIN);
 lv_obj_set_style_arc_color(arc,lv_color_hex(dialTint),LV_PART_INDICATOR);
 const float span=maxTemp(s)-minTemp(s);
 const int position=adjustable&&known(low)&&span>0?clampi((int)((low-minTemp(s))*1000.0f/span+0.5f),0,1000):0;
 if(dragSupported){
   if(!dragging)lv_arc_set_value(arc,position);
   lv_obj_set_style_bg_color(arc,lv_color_hex(0xffffff),LV_PART_KNOB);
   lv_obj_set_style_radius(arc,LV_RADIUS_CIRCLE,LV_PART_KNOB);
   lv_obj_set_style_border_width(arc,2,LV_PART_KNOB);
   lv_obj_set_style_border_color(arc,lv_color_hex(dialTint),LV_PART_KNOB);
   lv_obj_set_style_bg_opa(arc,adjustable?LV_OPA_COVER:LV_OPA_TRANSP,LV_PART_KNOB);
 }else lv_arc_set_angles(arc,135,135+position*270/1000);
 const auto* vf=font(a,large?40:d>=145?28:20);
 auto* value=child(root,VALUE);text(value,val);visible(value,true);
 layoutLabel(value,vf,cx-d*2/5,y+(wide?d/2-line(vf)/2:d*27/100),d*4/5,line(vf),t.text,LV_TEXT_ALIGN_CENTER);
 auto* info=child(root,INFO);visible(info,!wide);
 if(!wide)layoutLabel(info,captionFont,cx-d*2/5,y+d/2,d*4/5,line(captionFont),infoColour,LV_TEXT_ALIGN_CENTER);
 const int bs=clampi(d/5,26,large?80:40),by=y+d*73/100;
 auto* minus=child(root,CHILD_MINUS);auto* plus=child(root,CHILD_PLUS);
 visible(minus,true);visible(plus,true);
 styleButton(a,minus,cx-bs-gap/2,by,bs,bs,t,accent,false,adjustable,true,large?28:20);
 styleButton(a,plus,cx+gap/2,by,bs,bs,t,accent,false,adjustable,true,large?28:20);
 unsigned slot=0;const char* mode=s.modes;
 for(unsigned i=0;i<MODES;++i)visible(child(root,FIRST_MODE+i),false);
 while(*mode&&slot<count){
   const char* end=strchr(mode,',');const size_t len=end?size_t(end-mode):strlen(mode);
   for(unsigned i=0;i<MODES;++i)if(strlen(modeIds[i])==len&&!strncmp(mode,modeIds[i],len)){
     auto* b=child(root,FIRST_MODE+i);
     const int row=slot/cols,col=slot%cols,n=mn(cols,(int)count-row*cols);
     const int bw=mn(large?104:72,(w-(n-1)*modeGap)/n),rw=n*bw+(n-1)*modeGap;
     visible(b,true);
     styleButton(a,b,(w-rw)/2+col*(bw+modeGap),h-modeArea+gap+row*(modeH+modeGap),bw,modeH,t,accent,
       eq(p&&p->mode[0]?p->mode:s.state,modeIds[i]),s.available,false,large?20:14);
     ++slot;break;
   }
   if(!end)break;mode=end+1;
 }
 a->exchange_call(TACTULA_X_RENDER_DONE);
}
void render(const tactula_native_api* a){
 auto* root=(lv_obj_t*)a->render_parent;if(!root||!a->render_width||!a->render_height)return;
 const bool init=a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT;
 const bool detail=a->exchange_call(TACTULA_X_DETAIL_CONTEXT)==0;
 if(init&&!create(a,root,detail))return;
 if(lv_obj_get_child_count(root)!=FIRST_MODE+MODES+(detail?6:0))return;
 Snapshot s;readState(a,s);
 const char* entity=a->exchange->selection;
 auto* p=activePending(entity,s);
 char appearance[12],colour[16];readOption(a,"appearance",appearance,sizeof(appearance),"buttons");
 readOption(a,"accent",colour,sizeof(colour),"auto");
 tactula_native_theme t{};t.size=sizeof(t);if(a->theme_get(&t))return;
 uint32_t accent=a->theme_colour(0x68c4f2);
 if(colour[0]=='#'&&strlen(colour)==7)accent=(uint32_t)strtoul(colour+1,nullptr,16)&0xffffff;
 uint32_t infoColour=t.muted;
 if(eq(s.action,"heating"))infoColour=0xffb56b;else if(eq(s.action,"cooling"))infoColour=0x75bfff;
 const int w=a->render_width,h=a->render_height,gap=5;
 const bool large=w>=300&&h>=195;
 const auto* titleFont=font(a,large?28:w<200?14:20);
 const int titleH=line(titleFont);
 auto* title=child(root,TITLE);auto* value=child(root,VALUE);auto* info=child(root,INFO);
 text(title,s.name[0]?s.name:entity[0]?entity:"Climate");
 layoutLabel(title,titleFont,0,0,w,titleH,t.text,LV_TEXT_ALIGN_LEFT);
 const bool adjustable=canAdjust(s)&&!(p&&p->mode[0]);
 float low=p&&known(p->low)?p->low:range(s)?s.low:s.target;
 float high=p&&known(p->high)?p->high:range(s)?s.high:NAN;
 auto* arc=child(root,ARC);
 auto& x=*a->exchange;
 const bool dragSupported=a->exchange_call(TACTULA_X_ARC_DRAG)==0;
 const bool dragging=dragSupported&&x.has_progress&&adjustable&&known(low)&&maxTemp(s)>minTemp(s);
 if(dragging){
   const float target=dialTarget(s,x.progress,low,high);
   if(known(high))high+=target-low;
   low=target;
 }
 char val[48],now[24],details[85];
 if(!s.available)put(val,sizeof(val),!s.configured?"Select entity":s.pending?"Loading...":"Unavailable");
 else if(p&&p->mode[0])put(val,sizeof(val),word(p->mode));
 else if(canAdjust(s)&&known(low)){
   if(known(high))snprintf(val,sizeof(val),"%.4g–%.4g°",(double)low,(double)high);
   else formatTemp(val,sizeof(val),low);
 }else put(val,sizeof(val),word(s.state));
 formatTemp(now,sizeof(now),s.current);
 if(s.available&&known(s.current)&&s.action[0])snprintf(details,sizeof(details),"Now %s  •  %s",now,word(s.action));
 else if(s.available&&known(s.current))snprintf(details,sizeof(details),"Now %s",now);
 else put(details,sizeof(details),s.available?word(s.action):"");
 text(value,val);text(info,details);
 if(detail){
   layoutLabel(title,font(a,large?28:20),8,4,w-52,line(font(a,large?28:20)),t.text,LV_TEXT_ALIGN_LEFT);
   renderDetail(a,root,s,t,accent,infoColour,val,p,low,adjustable,dragSupported,dragging);return;
 }
 unsigned count=0;for(unsigned i=0;i<MODES;++i)if(modeSupported(s,i))++count;
 const bool wantsDial=eq(appearance,"dial");
 const int sideW=clampi(w/4,76,108);
 const int fullRoom=h-titleH-gap;
 const bool side=wantsDial&&count&&w>=250&&fullRoom>=110&&
   (int)count*24+((int)count-1)*gap<=fullRoom&&w-sideW-2*gap>=110;
 const int modeCols=count?mn((int)count,mx(1,w/60)):1;
 const int modeRows=count?((int)count+modeCols-1)/modeCols:0;
 const int modeH=wantsDial?26:large?32:26;
 const int modeArea=modeRows?modeRows*modeH+(modeRows-1)*gap+gap:0;
 const bool modesVisible=count&&(side||h-titleH-modeArea>=35);
 const int bottom=h-(modesVisible&&!side?modeArea:0);
 const int room=bottom-titleH-gap;
 const int dialW=side?w-sideW-2*gap:w;
 int d=mn(dialW-6,mn(room,440));
 const bool dial=wantsDial&&d>=110;
 const int cx=dialW/2;
 visible(arc,dial);
 if(dial&&adjustable&&dragSupported)lv_obj_add_flag(arc,LV_OBJ_FLAG_CLICKABLE);
 else lv_obj_remove_flag(arc,LV_OBJ_FLAG_CLICKABLE);
 const auto* infoFont=font(a,dial?(d>=240?20:d>=150?14:12):large?20:h<100?12:14);
 const int infoH=line(infoFont);
 int bw=0,bx=0,by=0;
 if(dial){
   const int y=titleH+gap+(room-d)/2,stroke=mx(5,d/18);
   pos(arc,cx-d/2,y,d,d);lv_obj_set_style_arc_width(arc,stroke,LV_PART_MAIN);
   lv_obj_set_style_arc_width(arc,stroke,LV_PART_INDICATOR);
   lv_obj_set_style_arc_color(arc,lv_color_hex(t.track),LV_PART_MAIN);
   lv_obj_set_style_arc_color(arc,lv_color_hex(s.available?infoColour:accent),LV_PART_INDICATOR);
   lv_obj_set_style_arc_rounded(arc,true,LV_PART_MAIN);lv_obj_set_style_arc_rounded(arc,true,LV_PART_INDICATOR);
   const float span=maxTemp(s)-minTemp(s);
   const int position=adjustable&&known(low)&&span>0?clampi((int)((low-minTemp(s))*1000.0f/span+0.5f),0,1000):0;
   if(dragSupported){
     if(!dragging)lv_arc_set_value(arc,position);
     lv_obj_set_style_bg_color(arc,lv_color_hex(accent),LV_PART_KNOB);
     lv_obj_set_style_bg_opa(arc,adjustable?LV_OPA_COVER:LV_OPA_TRANSP,LV_PART_KNOB);
   }else lv_arc_set_angles(arc,135,135+position*270/1000);
   const auto* f=font(a,d>=220?40:d>=150?28:20);
   layoutLabel(value,f,cx-d*3/8,y+d*27/100,d*3/4,line(f),t.text,LV_TEXT_ALIGN_CENTER);
   layoutLabel(info,infoFont,cx-d*2/5,y+d/2,d*4/5,infoH,infoColour,LV_TEXT_ALIGN_CENTER);
   bw=clampi(d/7,26,36);bx=cx-bw-gap/2;by=y+d*70/100;
 }else{
   bw=clampi(w/5,26,large?76:52);bw=mn(bw,mx(18,room-infoH-3));
   const auto* f=font(a,large?40:w<210?20:28);
   if(known(high)&&w<230)f=font(a,14);
   const int valueH=line(f);
   by=titleH+gap+mx(0,(room-infoH-bw)/2);bx=0;
   layoutLabel(value,f,bw+3,by+mx(0,(bw-valueH)/2),w-2*(bw+3),valueH,t.text,LV_TEXT_ALIGN_CENTER);
   layoutLabel(info,infoFont,0,bottom-infoH,w,infoH,infoColour,LV_TEXT_ALIGN_CENTER);
 }
 const bool controls=room>=30&&w>=85;
 visible(child(root,CHILD_MINUS),controls);visible(child(root,CHILD_PLUS),controls);
 visible(info,room>=bw+infoH+3||dial);
 visible(value,true);
 if(controls){
   styleButton(a,child(root,CHILD_MINUS),bx,by,bw,bw,t,accent,false,adjustable,true,dial?14:20);
   styleButton(a,child(root,CHILD_PLUS),dial?cx+gap/2:w-bw,by,bw,bw,t,accent,false,adjustable,true,dial?14:20);
 }
 unsigned slot=0;
 for(unsigned i=0;i<MODES;++i){
   auto* b=child(root,FIRST_MODE+i);bool show=modesVisible&&modeSupported(s,i);visible(b,show);
   if(!show)continue;
   int row=slot/modeCols,col=slot%modeCols;
   int colsThis=mn(modeCols,(int)count-row*modeCols);
   const int width=side?sideW:mn(92,(w-(colsThis-1)*gap)/colsThis);
   const int rowW=colsThis*width+(colsThis-1)*gap;
   const int sideH=side?clampi((fullRoom-((int)count-1)*gap)/(int)count,24,32):modeH;
   const int x=side?w-sideW:(w-rowW)/2+col*(width+gap);
   const int y=side?titleH+gap+(fullRoom-((int)count*sideH+((int)count-1)*gap))/2+slot*(sideH+gap):h-modeArea+gap+row*(modeH+gap);
   const char* selected=p&&p->mode[0]?p->mode:s.state;
   styleButton(a,b,x,y,width,sideH,t,accent,eq(selected,modeIds[i]),s.available,false,width<85?12:14);
   ++slot;
 }
 a->exchange_call(TACTULA_X_RENDER_DONE);
}
}
extern "C" void app_main(int argc,char** argv){
 if(argc!=1||!argv||!argv[0])return;
 auto* a=(const tactula_native_api*)argv[0];if(a->abi!=TACTULA_NATIVE_ABI||a->size<sizeof(*a)||!a->exchange)return;
 auto& x=*a->exchange;
 if(a->event==TACTULA_NATIVE_START){
   // Empty entity IDs mark unused entries; NaN fields are initialized on use.
   // Allocate in PSRAM rather than relying on relocated static array bounds.
   pending=static_cast<Pending*>(heap_caps_calloc(MAX_ENTITIES,sizeof(Pending),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
   if(!pending)return;
   put(x.entity,sizeof(x.entity),"climate");put(x.title,sizeof(x.title),"Climate entity");x.width=MAX_ENTITIES;
   if(a->exchange_call(TACTULA_X_SETTING_ENTITY)){heap_caps_free(pending);pending=nullptr;return;}
   put(x.module,sizeof(x.module),"climate");put(x.widget,sizeof(x.widget),"thermostat");
   put(x.title,sizeof(x.title),"Climate controls");put(x.icon,sizeof(x.icon),"mdi:thermostat");x.width=2;x.height=2;
   if(a->exchange_call(TACTULA_X_REGISTER)||a->exchange_call(TACTULA_X_RENDER_PERSISTENT)){heap_caps_free(pending);pending=nullptr;return;}
   x.width=1000;a->exchange_call(TACTULA_X_RENDER_INTERVAL);
   option(a,"appearance","Thermostat appearance","buttons|dial","buttons");
   option(a,"accent","Accent colour","@color","auto");
   put(x.widget,sizeof(x.widget),"thermostat");
   put(x.value,sizeof(x.value),"{\"appearance\":\"dial\"}");
   a->exchange_call(TACTULA_X_DETAIL_REGISTER);
   // Global opt-in, shared by inline widgets and long-press details.
   put(x.entity,sizeof(x.entity),"homeassistant");put(x.title,sizeof(x.title),"Climate");
   a->exchange_call(TACTULA_X_MENU);
   put(x.widget,sizeof(x.widget),"refresh");put(x.title,sizeof(x.title),"State refresh");
   put(x.value,sizeof(x.value),"For integrations with delayed heating/cooling reports. Adds one extra HA refresh after a successful command.");
   a->exchange_call(TACTULA_X_CARD);
   put(x.widget,sizeof(x.widget),"refresh_after_command");put(x.title,sizeof(x.title),"Refresh after temperature or mode change");
   put(x.entity,sizeof(x.entity),"checkbox");put(x.value,sizeof(x.value),"0");
   x.secondary[0]=0;x.width=x.height=x.has_progress=0;
   a->exchange_call(TACTULA_X_FIELD);
 }else if(a->event==TACTULA_NATIVE_STOP){heap_caps_free(pending);pending=nullptr;}
 else if(a->event==TACTULA_NATIVE_RENDER)render(a);
 else if(a->event==TACTULA_NATIVE_ACTION)action(a);
}
