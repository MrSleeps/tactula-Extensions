// News: display bounded cached RSS/Atom entries from a selected HA sensor.
#include "tactula_module_sdk.h"
#include <Arduino.h>
#include <lvgl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
namespace {
void put(char* d,size_t n,const char* s){strlcpy(d,s,n);}
int mn(int a,int b){return a<b?a:b;}
int mx(int a,int b){return a>b?a:b;}
void option(const tactula_native_api* a,const char* key,const char* title,const char* values,const char* initial){
 auto& x=*a->exchange;put(x.entity,sizeof(x.entity),key);put(x.title,sizeof(x.title),title);
 put(x.secondary,sizeof(x.secondary),values);put(x.value,sizeof(x.value),initial);
 a->exchange_call(TACTULA_X_WIDGET_OPTION);
}
int number(const tactula_native_api* a,const char* key,int fallback,int low,int high){
 auto& x=*a->exchange;put(x.entity,sizeof(x.entity),key);
 if(a->exchange_call(TACTULA_X_WIDGET_OPTION_READ))return fallback;
 char* end=nullptr;long v=strtol(x.value,&end,10);
 return end!=x.value&&!*end&&v>=low&&v<=high?(int)v:fallback;
}
bool enabled(const tactula_native_api* a,const char* key){
 auto& x=*a->exchange;put(x.entity,sizeof(x.entity),key);
 return a->exchange_call(TACTULA_X_WIDGET_OPTION_READ)==0&&!strcmp(x.value,"On");
}
void label(const tactula_native_api* a,lv_obj_t* root,unsigned i,const char* s,int px,uint32_t colour,int x,int y,int w,int h,lv_label_long_mode_t mode=LV_LABEL_LONG_MODE_DOTS){
 auto* l=lv_obj_get_child(root,i);
 if(!l)return;
 if(w<=0||h<=0||!s[0]){lv_obj_add_flag(l,LV_OBJ_FLAG_HIDDEN);return;}
 const auto* font=(const lv_font_t*)a->theme_font(px);
 if(!font)font=(const lv_font_t*)a->theme_font(px>=20?20:14);
 if(font)lv_obj_set_style_text_font(l,font,0);
 lv_obj_set_style_text_color(l,lv_color_hex(colour),0);
 lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_LEFT,0);
 lv_obj_set_pos(l,x,y);lv_obj_set_size(l,w,h);
 // Mode is stable for a widget; set on first use or changed text only.
 if(strcmp(lv_label_get_text(l),s))lv_label_set_long_mode(l,mode);
 if(strcmp(lv_label_get_text(l),s))lv_label_set_text(l,s);
 lv_obj_remove_flag(l,LV_OBJ_FLAG_HIDDEN);
}
void hide(lv_obj_t* root,unsigned i){auto* l=lv_obj_get_child(root,i);if(l)lv_obj_add_flag(l,LV_OBJ_FLAG_HIDDEN);}
struct Article {char title[129],summary[129],published[49];unsigned count;};
int field(const tactula_native_api* a,unsigned op,const char* member,unsigned i=0){
 auto& e=*a->exchange;put(e.widget,sizeof(e.widget),"entries");put(e.entity,sizeof(e.entity),member);e.width=1;e.selection_index=i;
 return a->exchange_call(op);
}
int read(const tactula_native_api* a,unsigned i,Article& out){
 auto& e=*a->exchange;
 out={};int rc=field(a,TACTULA_X_HA_ATTRIBUTE_READ,"title",i);
 if(rc!=1)return rc;
 put(out.title,sizeof(out.title),e.value);out.count=e.height;
 if(field(a,TACTULA_X_HA_ATTRIBUTE_READ,"summary",i)==1)put(out.summary,sizeof(out.summary),e.value);
 if(field(a,TACTULA_X_HA_ATTRIBUTE_READ,"published",i)==1)put(out.published,sizeof(out.published),e.value);
 return 1;
}
void render(const tactula_native_api* a){
 auto* root=(lv_obj_t*)a->render_parent;if(!root)return;
 auto& e=*a->exchange;
 const bool list=!strcmp(e.widget,"list"),ticker=!strcmp(e.widget,"ticker");
 constexpr unsigned labels=7;
 if(a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT){
  for(unsigned i=0;i<labels;++i){auto* l=lv_label_create(root);lv_label_set_long_mode(l,LV_LABEL_LONG_MODE_DOTS);}
 }
 if(lv_obj_get_child_count(root)<labels){a->exchange_call(TACTULA_X_RENDER_DONE);return;}
 tactula_native_theme t{};t.size=sizeof(t);
 if(a->theme_get(&t)){a->exchange_call(TACTULA_X_RENDER_DONE);return;}
 const int w=a->render_width,h=a->render_height,m=mn(12,mx(3,mn(w,h)/20)),W=mx(1,w-2*m),H=mx(1,h-2*m);
 unsigned next=0;
 char source[49]="News";
 const bool selected=!strncmp(e.selection,"sensor.",7);
 if(selected){
  put(e.entity,sizeof(e.entity),e.selection);
  if(!a->exchange_call(TACTULA_X_HA_STATE)&&e.title[0])put(source,sizeof(source),e.title);
 }
 Article first{};const int rc=selected?read(a,0,first):-1;
 const int headingPx=W>=400?20:14;
 const int headingH=headingPx+7;
 if(rc!=1){
  label(a,root,next++,!selected?"No default news feed":rc==0?"Loading headlines…":rc==-2?"No headlines":"News unavailable",14,t.muted,m,m,W,H);
 }else if(list){
  label(a,root,next++,source,headingPx,t.title,m,m,W,headingH);
  int px=W>=400?20:14,rowH=px+10,y=m+headingH+3;
  unsigned limit=mn(number(a,"entries",5,1,5),first.count);
  for(unsigned i=0;i<limit&&next<labels&&y+rowH<=m+H;++i){
   Article item{};if(i==0)item=first;else if(read(a,i,item)!=1)break;
   label(a,root,next++,item.title,px,t.text,m,y,W,rowH);y+=rowH;
  }
  if(next==1)label(a,root,next++,first.title,14,t.text,m,m+headingH,W,H-headingH);
 }else{
  unsigned interval=number(a,"rotation",10,5,60);
  unsigned idx=(millis()/(interval*1000u))%mx(1,first.count);
  Article item=first;if(idx&&read(a,idx,item)!=1){idx=0;item=first;}
  if(ticker){
   int px=H>=40?20:14;
   int sw=mn(W/3,mx(45,px*4)),lh=mn(H,px+8),y=m+(H-lh)/2;
   label(a,root,next++,source,px,t.title,m,y,sw,lh);
   const auto mode=enabled(a,"scroll")?LV_LABEL_LONG_MODE_SCROLL_CIRCULAR:LV_LABEL_LONG_MODE_DOTS;
   label(a,root,next++,item.title,px,t.text,m+sw+5,y,W-sw-5,lh,mode);
  }else{
   char meta[80];snprintf(meta,sizeof(meta),"%s  %u/%u",source,idx+1,first.count);
   label(a,root,next++,meta,headingPx,t.title,m,m,W,headingH);
   int px=W>=400?24:W>=200?20:14;
   int y=m+headingH+2,body=H-headingH-2;
   bool show=enabled(a,"summary")&&body>=90&&item.summary[0];
   int footer=body>=56&&item.published[0]?17:0;
   int titleH=show?mx(30,(body-footer)/2):body-footer;
   label(a,root,next++,item.title,px,t.text,m,y,W,titleH);
   y+=titleH;
   if(show){label(a,root,next++,item.summary,14,t.muted,m,y,W,m+H-footer-y);y=m+H-footer;}
   if(footer)label(a,root,next++,item.published,12,t.muted,m,m+H-footer,W,footer);
  }
 }
 for(unsigned i=next;i<labels;++i)hide(root,i);
 a->exchange_call(TACTULA_X_RENDER_DONE);
}
void reg(const tactula_native_api* a,const char* key,const char* name,unsigned w,unsigned h){
 auto& x=*a->exchange;put(x.module,sizeof(x.module),"news");put(x.widget,sizeof(x.widget),key);
 put(x.title,sizeof(x.title),name);put(x.icon,sizeof(x.icon),"mdi:newspaper");
 x.width=w;x.height=h;x.has_progress=0;
 if(a->exchange_call(TACTULA_X_REGISTER)||a->exchange_call(TACTULA_X_RENDER_PERSISTENT))return;
 x.width=1000;a->exchange_call(TACTULA_X_RENDER_INTERVAL);
 if(!strcmp(key,"list"))option(a,"entries","Headlines","1|2|3|4|5","5");
 else {
  option(a,"rotation","Rotate every (seconds)","5|10|15|20|30|60","10");
  if(!strcmp(key,"headline"))option(a,"summary","Show summary","Off|On","Off");
  else option(a,"scroll","Scroll long headlines","Off|On","Off");
 }
}
}
extern "C" void app_main(int argc,char** argv){
 if(argc!=1||!argv||!argv[0])return;
 const auto* a=(const tactula_native_api*)argv[0];if(a->abi!=TACTULA_NATIVE_ABI||a->size<sizeof(*a)||!a->exchange)return;
 auto& e=*a->exchange;
 if(a->event==TACTULA_NATIVE_START){
  put(e.entity,sizeof(e.entity),"sensor");put(e.title,sizeof(e.title),"News feed sensors");e.width=4;
  if(a->exchange_call(TACTULA_X_SETTING_ENTITY))return;
  put(e.entity,sizeof(e.entity),"homeassistant");put(e.title,sizeof(e.title),"News");a->exchange_call(TACTULA_X_MENU);
  put(e.widget,sizeof(e.widget),"feed");put(e.title,sizeof(e.title),"News feeds");put(e.value,sizeof(e.value),"Choose a default feed for all News widgets.");a->exchange_call(TACTULA_X_CARD);
  put(e.widget,sizeof(e.widget),"default_feed");put(e.title,sizeof(e.title),"Default news feed");
  put(e.entity,sizeof(e.entity),"ha_entity");put(e.secondary,sizeof(e.secondary),"sensor");e.value[0]=0;e.width=0;e.height=0;e.has_progress=0;
  if(a->exchange_call(TACTULA_X_FIELD))return;
  put(e.widget,sizeof(e.widget),"default_feed");put(e.entity,sizeof(e.entity),"entries");
  if(a->exchange_call(TACTULA_X_ENTITY_POLICY))return;
  if(field(a,TACTULA_X_HA_ATTRIBUTE_REGISTER,"title")||field(a,TACTULA_X_HA_ATTRIBUTE_REGISTER,"summary")||field(a,TACTULA_X_HA_ATTRIBUTE_REGISTER,"published"))return;
  reg(a,"headline","Headline",3,2);reg(a,"list","News list",4,3);reg(a,"ticker","News ticker",4,1);
 }else if(a->event==TACTULA_NATIVE_RENDER)render(a);
}
