// Weather Plus: cached HA observations, native theme-aware dashboard/detail.
#include "tactula_module_sdk.h"
#include <Arduino.h>
#include <lvgl.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
namespace {
void put(char* d,size_t n,const char* s){strlcpy(d,s,n);}
int mn(int a,int b){return a<b?a:b;}
int mx(int a,int b){return a>b?a:b;}
struct Metric {const char* key;const char* title;};
const Metric metrics[]={
 {"apparent_temperature","Feels like"},{"humidity","Humidity"},{"wind_speed","Wind"},
 {"precipitation_probability","Rain chance"},{"dew_point","Dew point"},{"pressure","Pressure"},
 {"uv_index","UV index"},{"wind_gust_speed","Gusts"},{"visibility","Visibility"},{"wind_bearing","Direction"}};
bool attribute(const tactula_native_api* a,const char* key,char* out,size_t n){
 auto& x=*a->exchange;put(x.entity,sizeof(x.entity),x.selection);put(x.widget,sizeof(x.widget),key);
 if(a->exchange_call(TACTULA_X_HA_WEATHER_ATTRIBUTE)){put(out,n,"--");return false;}
 char* end=nullptr;
 const float value=strtof(x.value,&end);
 if(end==x.value||*end||!isfinite(value)){put(out,n,"--");return false;}
 const bool whole=!strcmp(key,"humidity")||!strcmp(key,"precipitation_probability")||!strcmp(key,"wind_bearing");
 const bool compactUnit=!strcmp(x.unit,"%")||!strcmp(x.unit,"°")||!strcmp(x.unit,"°C")||!strcmp(x.unit,"°F");
 const float rounded=(value>-0.05f&&value<0.05f)?0.0f:value;
 snprintf(out,n,whole?"%.0f%s%s":"%.1f%s%s",static_cast<double>(rounded),x.unit[0]&&!compactUnit?" ":"",x.unit);return true;
}
const char* glyph(const char* s){
 if(!strcmp(s,"sunny"))return "mdi:weather-sunny";
 if(!strcmp(s,"clear-night"))return "mdi:weather-night";
 if(!strcmp(s,"partlycloudy"))return "mdi:weather-partly-cloudy";
 if(!strcmp(s,"cloudy"))return "mdi:weather-cloudy";
 if(!strcmp(s,"fog"))return "mdi:weather-fog";
 if(!strcmp(s,"snowy")||!strcmp(s,"snowy-rainy"))return "mdi:weather-snowy";
 if(!strcmp(s,"lightning")||!strcmp(s,"lightning-rainy"))return "mdi:weather-lightning";
 if(!strcmp(s,"windy")||!strcmp(s,"windy-variant"))return "mdi:weather-windy";
 if(!strcmp(s,"hail"))return "mdi:weather-hail";
 if(!strcmp(s,"rainy")||!strcmp(s,"pouring"))return "mdi:weather-rainy";
 return "mdi:weather-cloudy";
}
const char* condition(const char* s){
 if(!strcmp(s,"clear-night"))return "Clear night";
 if(!strcmp(s,"partlycloudy"))return "Partly cloudy";
 if(!strcmp(s,"lightning-rainy"))return "Thunderstorms";
 if(!strcmp(s,"snowy-rainy"))return "Sleet";
 if(!strcmp(s,"windy-variant"))return "Windy";
 return s;
}
void text(const tactula_native_api* a,lv_obj_t* o,const char* s,int px,uint32_t rgb,int x,int y,int w,int h,bool center=false){
 const auto* f=(const lv_font_t*)a->theme_font(px);
 if(!f)f=(const lv_font_t*)a->theme_font(px>=40?40:px>=28?28:px>=20?20:14);
 if(f)lv_obj_set_style_text_font(o,f,0);
 lv_obj_set_style_text_color(o,lv_color_hex(rgb),0);
 lv_obj_set_style_text_align(o,center?LV_TEXT_ALIGN_CENTER:LV_TEXT_ALIGN_LEFT,0);
 lv_obj_set_pos(o,x,y);lv_obj_set_size(o,mx(1,w),mx(1,h));
 if(strcmp(lv_label_get_text(o),s))lv_label_set_text(o,s);
 lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);
}
// ABI 1 exposes themed fonts by size, not weight. A second label offset
// by one pixel gives headings a heavier stroke using the same font and
// colour, without allocating another font or changing the firmware ABI.
// Use equal widths so ellipsis/wrapping remains identical on both layers.
void heading(const tactula_native_api* a,lv_obj_t* o,lv_obj_t* weight,const char* s,int px,uint32_t rgb,int x,int y,int w,int h,bool center=false){
 if(w<=1){text(a,o,s,px,rgb,x,y,w,h,center);return;}
 text(a,o,s,px,rgb,x,y,w-1,h,center);
 text(a,weight,s,px,rgb,x+1,y,w-1,h,center);
}
void icon(const tactula_native_api* a,lv_obj_t* o,const char* s,int px,uint32_t rgb,int x,int y,int w,int h){
 px=mn(64,mx(8,px));
 uint32_t cp=0;const auto* f=(const lv_font_t*)a->theme_icon(glyph(s),px,&cp);
 if(!f||!cp){px=28;f=(const lv_font_t*)a->theme_icon(glyph(s),px,&cp);}
 char b[5]={};if(f&&cp&&cp<=0x10ffff){
 if(cp<128)b[0]=cp;else if(cp<2048){b[0]=0xc0|(cp>>6);b[1]=0x80|(cp&63);}
 else if(cp<65536){b[0]=0xe0|(cp>>12);b[1]=0x80|((cp>>6)&63);b[2]=0x80|(cp&63);}
 else{b[0]=0xf0|(cp>>18);b[1]=0x80|((cp>>12)&63);b[2]=0x80|((cp>>6)&63);b[3]=0x80|(cp&63);}
 }
 if(!f||!b[0]){text(a,o,"?",14,rgb,x,y,w,h,true);return;}
 // Apply the symbol font before assigning the glyph; do not measure it with the text font.
 lv_obj_set_style_text_font(o,f,0);
 lv_label_set_long_mode(o,LV_LABEL_LONG_MODE_CLIP);
 lv_obj_set_style_text_color(o,lv_color_hex(rgb),0);
 lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
 lv_obj_set_pos(o,x,y);lv_obj_set_size(o,mx(1,w),mx(1,h));
 if(strcmp(lv_label_get_text(o),b))lv_label_set_text(o,b);
 lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);
}
void option(const tactula_native_api* a,const char* key,const char* title,const char* values,const char* initial){
 auto& x=*a->exchange;put(x.entity,sizeof(x.entity),key);put(x.title,sizeof(x.title),title);
 put(x.secondary,sizeof(x.secondary),values);put(x.value,sizeof(x.value),initial);
 a->exchange_call(TACTULA_X_WIDGET_OPTION);
}
bool readOption(const tactula_native_api* a,const char* key){
 auto& x=*a->exchange;put(x.entity,sizeof(x.entity),key);
 return a->exchange_call(TACTULA_X_WIDGET_OPTION_READ)==0;
}
bool animation(const tactula_native_api* a){
 return !readOption(a,"animate")||strcmp(a->exchange->value,"Off");
}
uint32_t weatherColour(const tactula_native_api* a){
 const uint32_t fallback=a->theme_colour(0x48A5FF);
 if(!readOption(a,"icon_colour"))return fallback;
 const char* value=a->exchange->value;
 if(value[0]!='#'||strlen(value)!=7)return fallback;
 uint32_t rgb=0;
 for(unsigned i=1;i<7;++i){
  char ch=value[i];unsigned digit;
  if(ch>='0'&&ch<='9')digit=ch-'0';
  else if(ch>='a'&&ch<='f')digit=ch-'a'+10;
  else if(ch>='A'&&ch<='F')digit=ch-'A'+10;
  else return fallback;
  rgb=(rgb<<4)|digit;
 }
 return rgb;
}
void weatherIcon(const tactula_native_api* a,lv_obj_t* o,unsigned index,const char* state,int px,uint32_t rgb,int x,int y,int w,int h,bool animate){
 // Copy condition before the exchange, which may alias the caller's buffer.
 char condition[65];put(condition,sizeof(condition),state);
 lv_obj_set_pos(o,x,y);lv_obj_set_size(o,mx(1,w),mx(1,h));
 auto& e=*a->exchange;put(e.icon,sizeof(e.icon),condition);e.selection_index=index;
 e.width=mn(64,mn(px,mn(w,h)));e.has_progress=animate?1:0;e.height=(rgb&0xffffff)+1;
 if(a->exchange_call(TACTULA_X_WEATHER_ARTWORK)==0){
  if(lv_label_get_text(o)[0])lv_label_set_text(o,"");
  lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);
 }else icon(a,o,condition,px,rgb,x,y,w,h);
}
constexpr unsigned count=25; // final label is the heading weight layer
// Host localises hourly timestamps; daily dates retain provider calendar dates.
void forecastLabel(const char* dt,bool daily,char* out,size_t cap){
 if(strlen(dt)<10){put(out,cap,"--");return;}
 if(daily){
  int y=0,m=0,d=0;
  if(sscanf(dt,"%4d-%2d-%2d",&y,&m,&d)==3&&y>=1900&&m>=1&&m<=12&&d>=1&&d<=31){
   // Gregorian weekday, Sunday=0; no timezone or libc time conversion needed.
   static const int offsets[]={0,3,2,5,0,3,5,1,4,6,2,4};
   static const char* const days[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
   if(m<3)--y;put(out,cap,days[(y+y/4-y/100+y/400+offsets[m-1]+d)%7]);return;
  }
  snprintf(out,cap,"%.2s/%.2s",dt+8,dt+5);return;
 }
 if(strlen(dt)<16){put(out,cap,"--");return;}
 snprintf(out,cap,"%.5s",dt+11);
}
// Use the same exchange preparation for standalone widgets and popup rows.
// Other operations share this structure; clear their output fields before a forecast read.
int forecastPoint(const tactula_native_api* a,bool daily,unsigned index){
 auto& e=*a->exchange;char selected[64],config[64];
 put(selected,sizeof(selected),e.selection);put(config,sizeof(config),e.config);
 memset(&e,0,sizeof(e));put(e.selection,sizeof(e.selection),selected);put(e.config,sizeof(e.config),config);
 put(e.entity,sizeof(e.entity),selected);put(e.widget,sizeof(e.widget),daily?"daily":"hourly");
 e.selection_index=index;e.progress=-1;
 return a->exchange_call(TACTULA_X_HA_WEATHER_FORECAST);
}
// Use the shared host font sizes, rather than allocating a new TTF size on
// every resize. Measure the actual themed line heights (including fallbacks).
int forecastLine(const tactula_native_api* a,int px){
 const auto* f=(const lv_font_t*)a->theme_font(px);
 return f?lv_font_get_line_height(f)+2:px+4;
}
struct ForecastLayout {
 int titlePx,titleH,bodyY,bodyH,cols,cw;
 int timePx,timeH,tempPx,tempH,extraPx,extraH,iconPx,iconH,gap;
 bool stacked;
};
ForecastLayout forecastLayout(const tactula_native_api* a,int W,int H,int limit){
 ForecastLayout l{};
 l.cols=mx(1,mn(limit,W/56));l.cw=mx(1,W/l.cols);
 l.titlePx=W>=300&&H>=200?20:14;
 l.titleH=mn(H,forecastLine(a,l.titlePx));
 l.bodyY=mn(H,l.titleH+4);l.bodyH=H-l.bodyY;
 // Largest fitting tier first. Each reserves a usable icon as well as all
 // three text rows. Width guards leave space for times and signed temperatures.
 struct Tier {int width,time,temp,extra,icon;};
 const Tier tiers[]={{150,20,40,20,56},{105,20,28,20,48},
                     {90,14,28,14,40},{72,14,20,14,36},{56,12,14,12,24}};
 for(const auto& t:tiers){
  if(l.cw<t.width)continue;
  int th=forecastLine(a,t.time),vh=forecastLine(a,t.temp),eh=forecastLine(a,t.extra);
  int available=l.bodyH-th-vh-eh-10; // inter-row spacing and 4px icon clearance
  if(available<t.icon)continue;
  l.stacked=true;l.timePx=t.time;l.timeH=th;l.tempPx=t.temp;l.tempH=vh;
  l.extraPx=t.extra;l.extraH=eh;
  l.iconPx=mn(64,mn(l.cw-4,available));l.iconH=l.iconPx+4;
  // Distribute unused height around and between the four rows.
  l.gap=(l.bodyH-th-vh-eh-l.iconH)/5;
  return l;
 }
 // Shallow tiles retain a compact layout. Only show rows that fit; there
 // is no extra precipitation row in compact mode, as before.
 l.timePx=12;l.timeH=forecastLine(a,12);
 l.tempPx=12;l.tempH=forecastLine(a,12);
 l.iconPx=mn(24,l.cw/2);l.iconH=l.iconPx+4;
 int remaining=l.bodyH-l.timeH;
 if(remaining<l.tempH){l.timeH=0;remaining=l.bodyH;}
 if(l.cw<56||remaining<l.iconH)l.iconPx=l.iconH=0;
 if(!l.iconPx&&remaining>=forecastLine(a,14)){l.tempPx=14;l.tempH=forecastLine(a,14);}
 l.tempH=mn(l.tempH,mx(0,remaining));
 return l;
}
void forecastRender(const tactula_native_api* a,bool daily){
 auto* root=(lv_obj_t*)a->render_parent;if(!root)return;
 constexpr unsigned labels=26; // preserve forecast and artwork indices
 if(a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT)
  for(unsigned i=0;i<labels;++i){auto* l=lv_label_create(root);lv_label_set_long_mode(l,LV_LABEL_LONG_MODE_DOTS);}
 if(lv_obj_get_child_count(root)<labels)return;
 auto child=[&](unsigned i){return lv_obj_get_child(root,i);};
 for(unsigned i=0;i<labels;++i)lv_obj_add_flag(child(i),LV_OBJ_FLAG_HIDDEN);
 tactula_native_theme t{};t.size=sizeof(t);if(a->theme_get(&t))return;
 int w=a->render_width,h=a->render_height;
 if(w<=0||h<=0){a->exchange_call(TACTULA_X_RENDER_DONE);return;}
 int m=mn((mn(w,h)-1)/2,mn(12,mx(3,mn(w,h)/20))),W=w-2*m,H=h-2*m;
 auto& e=*a->exchange;
 if(strncmp(e.selection,"weather.",8)){
  text(a,child(0),"Select weather entity",14,t.muted,m,m,W,H,true);
  a->exchange_call(TACTULA_X_RENDER_DONE);return;
 }
 bool animated=animation(a);
 int limit=6;if(readOption(a,"entries")){const char* v=e.value;if(v[0]>='3'&&v[0]<='6'&&!v[1])limit=v[0]-'0';}
 const auto l=forecastLayout(a,W,H,limit);
 heading(a,child(0),child(25),daily?"Daily forecast":"Hourly forecast",l.titlePx,t.title,m,m,W,l.titleH);
 if(!l.bodyH){a->exchange_call(TACTULA_X_RENDER_DONE);return;}
 uint32_t accent=weatherColour(a);
 unsigned shown=0;int result=0;
 for(int i=0;i<l.cols;++i){
  result=forecastPoint(a,daily,i);if(result!=1)break;
  char when[24],temp[64],extra[64],state[65];forecastLabel(e.title,daily,when,sizeof(when));
  snprintf(temp,sizeof(temp),"%s%s",e.value[0]?e.value:"--",e.value[0]?e.unit:"");
  if(daily&&e.secondary[0])snprintf(extra,sizeof(extra),"%s%s",e.secondary,e.unit);
  else if(e.secondary_title[0])snprintf(extra,sizeof(extra),"%s%%",e.secondary_title);
  else extra[0]=0;
  put(state,sizeof(state),e.icon);
  // Fractional column boundaries use the whole width even when W is not
  // divisible by the entry count.
  int x=m+i*W/l.cols,cw=m+(i+1)*W/l.cols-x,y=m+l.bodyY;unsigned j=1+4*i;
  if(l.stacked){
   y+=l.gap;
   text(a,child(j),when,l.timePx,t.muted,x,y,cw,l.timeH,true);y+=l.timeH+l.gap;
   weatherIcon(a,child(j+1),j+1,state,l.iconPx,accent,x,y,cw,l.iconH,animated);y+=l.iconH+l.gap;
   text(a,child(j+2),temp,l.tempPx,t.text,x,y,cw,l.tempH,true);y+=l.tempH+l.gap;
   if(extra[0])text(a,child(j+3),extra,l.extraPx,t.muted,x,y,cw,l.extraH,true);
  }else{
   if(l.timeH){text(a,child(j),when,l.timePx,t.muted,x,y,cw,l.timeH,true);y+=l.timeH;}
   int row=mx(l.iconH,l.tempH);y+=mx(0,(m+H-y-row)/2);
   int iw=l.iconPx?mn(28,cw/2):0;
   if(iw)weatherIcon(a,child(j+1),j+1,state,l.iconPx,accent,x,y,iw,l.iconH,animated);
   if(l.tempH)text(a,child(j+2),temp,l.tempPx,t.text,x+iw,y+(row-l.tempH)/2,cw-iw,l.tempH,true);
  }
  ++shown;
 }
 if(!shown)text(a,child(1),result==-1?"Forecast unavailable":result==-2?"No forecast":"Loading forecast...",14,t.muted,m,m+l.bodyY,W,l.bodyH,true);
 a->exchange_call(TACTULA_X_RENDER_DONE);
}
void registerExtra(const tactula_native_api* a,const char* key,const char* name,const char* ico,unsigned width,unsigned height){
 auto& x=*a->exchange;
 put(x.module,sizeof(x.module),"weather-plus");put(x.widget,sizeof(x.widget),key);
 put(x.title,sizeof(x.title),name);put(x.icon,sizeof(x.icon),ico);
 x.width=width;x.height=height;x.has_progress=0;
 if(a->exchange_call(TACTULA_X_REGISTER)||a->exchange_call(TACTULA_X_RENDER_PERSISTENT))return;
 // Forecast replies update an independent cache, not the entity's state revision.
 x.width=250;a->exchange_call(TACTULA_X_RENDER_INTERVAL);
 if(!strcmp(key,"hourly")||!strcmp(key,"daily")){
#if defined(BOARD_IS_JC8012P4A1C)
  option(a,"animate","Animate weather icons","On|Off","On");
#else
  // Multiple concurrent sprite strips can overwhelm the S3 renderer.
  // Existing explicit choices are retained; new/unset widgets default off.
  option(a,"animate","Animate icons (may slow S3)","Off|On","Off");
#endif
  option(a,"icon_colour","Weather icon colour","@color","auto");
  option(a,"entries","Forecast entries","3|4|5|6","6");
 }
}

void windRender(const tactula_native_api* a){
 auto* root=(lv_obj_t*)a->render_parent;if(!root)return;
 if(a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT)
  for(unsigned i=0;i<13;++i){auto* l=lv_label_create(root);lv_label_set_long_mode(l,LV_LABEL_LONG_MODE_DOTS);}
 if(lv_obj_get_child_count(root)<13)return;
 auto child=[&](unsigned i){return lv_obj_get_child(root,i);};
 for(unsigned i=0;i<13;++i)lv_obj_add_flag(child(i),LV_OBJ_FLAG_HIDDEN);
 tactula_native_theme t{};t.size=sizeof(t);if(a->theme_get(&t))return;
 auto& e=*a->exchange;int w=a->render_width,h=a->render_height,m=mn(12,mx(3,mn(w,h)/20));
 int W=mx(1,w-2*m),H=mx(1,h-2*m);
 heading(a,child(0),child(12),"Wind & conditions",14,t.title,m,m,W,20);
 if(strncmp(e.selection,"weather.",8)){
  text(a,child(1),"Select weather entity",14,t.muted,m,m+24,W,mx(1,H-24),true);
 }else{
  char speed[64],direction[64],value[64];attribute(a,"wind_speed",speed,sizeof(speed));
  bool hasDirection=attribute(a,"wind_bearing",direction,sizeof(direction));
  if(hasDirection){
   char* end=nullptr;float deg=strtof(e.value,&end);
   if(end!=e.value&&!*end&&isfinite(deg)&&deg>=0&&deg<=360){
    static const char* const names[]={"N","NE","E","SE","S","SW","W","NW"};
    unsigned sector=(unsigned)((deg+22.5f)/45.0f)&7;char out[64];
    snprintf(out,sizeof(out),"%s %s",names[sector],direction);put(direction,sizeof(direction),out);
   }
  }
  text(a,child(1),speed,W>=200?28:20,t.text,m,m+24,W,32);
  if(hasDirection&&H>=74)text(a,child(2),direction,14,t.muted,m,m+58,W,20);
  const Metric extra[]={{"wind_gust_speed","Gusts"},{"pressure","Pressure"},{"humidity","Humidity"},{"visibility","Visibility"}};
  int y=m+82,cols=W>=170?2:1,cw=mx(1,W/cols);unsigned shown=0;
  for(unsigned i=0;i<4;++i){if(!attribute(a,extra[i].key,value,sizeof(value)))continue;
   int yy=y+(shown/cols)*34;if(yy+34>m+H)break;int xx=m+(shown%cols)*cw;
   text(a,child(3+shown*2),extra[i].title,12,t.muted,xx,yy,cw,16);
   text(a,child(4+shown*2),value,14,t.text,xx,yy+16,cw,18);++shown;
  }
 }
 a->exchange_call(TACTULA_X_RENDER_DONE);
}
// Detail uses static forecast icons even when the dashboard hero is animated.
// Both sections read the same bounded host cache as the standalone widgets.
void popupField(const tactula_native_api* a,const char* key,const char* label,const char* kind,const char* initial,const char* choices=""){
 auto& e=*a->exchange;put(e.widget,sizeof(e.widget),key);put(e.title,sizeof(e.title),label);
 put(e.entity,sizeof(e.entity),kind);put(e.value,sizeof(e.value),initial);put(e.secondary,sizeof(e.secondary),choices);
 e.width=0;e.height=0;e.has_progress=0;a->exchange_call(TACTULA_X_FIELD);
}
bool popupEnabled(const tactula_native_api* a,const char* key){
 auto& e=*a->exchange;put(e.widget,sizeof(e.widget),key);
 return a->exchange_call(TACTULA_X_FIELD_READ)!=0||strcmp(e.value,"0");
}
int popupEntries(const tactula_native_api* a,const char* key){
 auto& e=*a->exchange;put(e.widget,sizeof(e.widget),key);
 if(a->exchange_call(TACTULA_X_FIELD_READ)==0&&e.value[0]>='3'&&e.value[0]<='6'&&!e.value[1])return e.value[0]-'0';
 return 6;
}
void detailForecast(const tactula_native_api* a,lv_obj_t* root,const tactula_native_theme& t,bool daily,unsigned base,int x,int y,int w,int h,uint32_t colour,int limit){
 auto child=[&](unsigned i){return lv_obj_get_child(root,i);};
 heading(a,child(base),child(daily?75:74),daily?"Daily forecast":"Hourly forecast",14,t.title,x,y,w,20);
 int cols=mx(1,mn(limit,w/49)),cw=mx(1,w/cols);
 int iconSize=mn(36,mx(16,h-65));
 auto& e=*a->exchange;unsigned shown=0;int rc=0;
 for(int i=0;i<cols;++i){
  rc=forecastPoint(a,daily,i);if(rc!=1)break;
  char when[24],temp[64],extra[64];forecastLabel(e.title,daily,when,sizeof(when));
  snprintf(temp,sizeof(temp),"%s%s",e.value[0]?e.value:"--",e.value[0]?e.unit:"");
  if(daily&&e.secondary[0])snprintf(extra,sizeof(extra),"%s%s",e.secondary,e.unit);
  else if(e.secondary_title[0])snprintf(extra,sizeof(extra),"%s%%",e.secondary_title);
  else extra[0]=0;
  unsigned j=base+1+i*4;int xx=x+i*cw,yy=y+21;
  text(a,child(j),when,12,t.muted,xx,yy,cw,15,true);yy+=15;
  icon(a,child(j+1),e.icon,iconSize,colour,xx,yy,cw,iconSize+3);yy+=iconSize+3;
  text(a,child(j+2),temp,14,t.text,xx,yy,cw,18,true);yy+=18;
  if(yy+14<=y+h)text(a,child(j+3),extra,12,t.muted,xx,yy,cw,14,true);
  ++shown;
 }
 if(!shown)text(a,child(base+1),rc==-1?"Forecast unavailable":rc==-2?"No forecast":"Loading forecast...",14,t.muted,x,y+24,w,mx(1,h-24),true);
}
void detailRender(const tactula_native_api* a){
 auto* root=(lv_obj_t*)a->render_parent;if(!root)return;
 constexpr unsigned labels=76; // final two labels add weight to forecast section headings
 if(a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT)
  for(unsigned i=0;i<labels;++i){auto* l=lv_label_create(root);lv_label_set_long_mode(l,LV_LABEL_LONG_MODE_DOTS);}
 if(lv_obj_get_child_count(root)<labels)return;
 auto child=[&](unsigned i){return lv_obj_get_child(root,i);};
 for(unsigned i=0;i<labels;++i)lv_obj_add_flag(child(i),LV_OBJ_FLAG_HIDDEN);
 tactula_native_theme t{};t.size=sizeof(t);if(a->theme_get(&t))return;
 auto& e=*a->exchange;int m=8,W=mx(1,(int)a->render_width-2*m),H=mx(1,(int)a->render_height-2*m);
 const bool selected=!strncmp(e.selection,"weather.",8)&&e.selection[8];
 if(!selected){text(a,child(1),"Select weather entity",20,t.text,m,m,W,H,true);a->exchange_call(TACTULA_X_RENDER_DONE);return;}
 uint32_t colour=a->theme_colour(0x48A5FF);
 put(e.widget,sizeof(e.widget),"popup_colour");
 if(a->exchange_call(TACTULA_X_FIELD_READ)==0&&e.value[0]=='#'&&strlen(e.value)==7){
  uint32_t rgb=0;bool valid=true;
  for(unsigned i=1;i<7;++i){
   char ch=e.value[i];unsigned digit;
   if(ch>='0'&&ch<='9')digit=ch-'0';
   else if(ch>='a'&&ch<='f')digit=ch-'a'+10;
   else if(ch>='A'&&ch<='F')digit=ch-'A'+10;
   else{valid=false;break;}
   rgb=(rgb<<4)|digit;
  }
  if(valid)colour=rgb;
 }
 char state[129]={},name[49]={},temp[48]="--";
 put(e.entity,sizeof(e.entity),e.selection);
 const int rc=a->exchange_call(TACTULA_X_HA_STATE);
 const bool ok=rc==0;
 if(ok){put(state,sizeof(state),e.value);put(name,sizeof(name),e.title);attribute(a,"temperature",temp,sizeof(temp));}
 const int hero=H>=350?88:60;
 const int side=hero-8;
 if(ok)weatherIcon(a,child(0),0,state,side,colour,m,m,side,hero,animation(a));
 text(a,child(1),ok?temp:!selected?"Select weather entity":rc==1?"Loading weather...":"Weather unavailable",ok?28:14,t.text,m+side+8,m+2,mx(1,W-side-52),32);
 if(ok)text(a,child(2),condition(state),14,t.text,m+side+8,m+35,mx(1,W-side-52),18);
 if(ok&&hero>=80)text(a,child(3),name,12,t.muted,m+side+8,m+56,mx(1,W-side-52),18);
 // Popup sections are globally configured in Weather Plus settings.
 const bool hourly=popupEnabled(a,"popup_hourly"),daily=popupEnabled(a,"popup_daily"),conditions=popupEnabled(a,"popup_conditions");
 const int hours=popupEntries(a,"popup_hours"),days=popupEntries(a,"popup_days");
 const int rows=(hourly?1:0)+(daily?1:0);
 const bool wide=W>=680&&hourly&&daily;
 int y=m+hero+5;
 const int section=mn(H>=350?116:98,mx(76,(H-hero-12)/mx(1,wide?1:rows)));
 if(wide){
  int half=(W-12)/2;
  detailForecast(a,root,t,false,24,m,y,half,section,colour,hours);
  detailForecast(a,root,t,true,49,m+half+12,y,W-half-12,section,colour,days);
  y+=section+8;
 }else{
  if(hourly){detailForecast(a,root,t,false,24,m,y,W,section,colour,hours);y+=section+5;}
  if(daily){detailForecast(a,root,t,true,49,m,y,W,section,colour,days);y+=section+5;}
 }
 int cols=W>=500?3:2,cw=mx(1,(W-6*(cols-1))/cols);unsigned shown=0;
 for(unsigned i=0;conditions&&ok&&i<sizeof(metrics)/sizeof(metrics[0]);++i){
  char val[64];if(!attribute(a,metrics[i].key,val,sizeof(val)))continue;
  int yy=y+(shown/cols)*34;if(yy+34>m+H)break;
  int xx=m+(shown%cols)*(cw+6);
  text(a,child(4+shown*2),metrics[i].title,12,t.muted,xx,yy,cw,16);
  text(a,child(5+shown*2),val,14,t.text,xx,yy+16,cw,18);++shown;
 }
 a->exchange_call(TACTULA_X_RENDER_DONE);
}
void render(const tactula_native_api* a){
 auto* root=(lv_obj_t*)a->render_parent;if(!root)return;
 bool detail=a->exchange_call(TACTULA_X_DETAIL_CONTEXT)==0;
 if(detail){detailRender(a);return;}
 if(a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT){
  for(unsigned i=0;i<count;++i){auto* l=lv_label_create(root);lv_label_set_long_mode(l,LV_LABEL_LONG_MODE_DOTS);}
 }
 if(lv_obj_get_child_count(root)<count)return;
 auto child=[&](unsigned i){return lv_obj_get_child(root,i);};
 for(unsigned i=0;i<count;++i)lv_obj_add_flag(child(i),LV_OBJ_FLAG_HIDDEN);
 tactula_native_theme t{};t.size=sizeof(t);if(a->theme_get(&t))return;
 auto& e=*a->exchange;char state[129]={},name[49]={},temp[48]="--";
 put(e.entity,sizeof(e.entity),e.selection);
 bool selected=!strncmp(e.selection,"weather.",8)&&e.selection[8];
 const int rc=selected?a->exchange_call(TACTULA_X_HA_STATE):-1;
 bool ok=rc==0;
 if(ok){put(state,sizeof(state),e.value);put(name,sizeof(name),e.title);attribute(a,"temperature",temp,sizeof(temp));}
 else put(state,sizeof(state),!selected?"Select weather entity":rc==1?"Loading weather...":"Weather unavailable");
 int w=a->render_width,h=a->render_height,m=mn(12,mx(3,mn(w,h)/20));
 int W=mx(1,w-2*m),H=mx(1,h-2*m);
 const uint32_t accent=weatherColour(a);
 if(!ok){
  int reserve=detail?44:0;
  heading(a,child(1),child(24),"Weather Plus",20,t.text,m,m+mx(0,H/2-28),W-reserve,26,true);
  text(a,child(2),state,14,t.muted,m,m+mx(0,H/2),W-reserve,22,true);
  if(selected&&H>=85)text(a,child(3),e.selection,12,t.muted,m,m+H/2+23,W-reserve,18,true);
  a->exchange_call(TACTULA_X_RENDER_DONE);return;
 }
 bool animated=animation(a);
 bool wide=W>=300&&H>=120;
 int reserve=detail?(W>=650?64:44):0;
 int titlePx=W>=650?20:14;
 if(H<55){int side=mn(H,40);weatherIcon(a,child(0),0,state,side,accent,m,m,side,H,animated);
 text(a,child(1),temp,H>=30?20:14,t.text,m+side+4,m,W-side-4,H);a->exchange_call(TACTULA_X_RENDER_DONE);return;}
 const bool large=W>=650&&H>=250;
 if(large)m=20;
 W=mx(1,w-2*m);H=mx(1,h-2*m);
 int hero=mn(H,wide?mn(130,mx(76,H/3)):mx(46,H/2));
 int side=mn(hero-8,large?100:wide?88:58);
 int heroGap=large?18:8;
 int tx=m+side+heroGap,tw=mx(1,W-side-heroGap-reserve);
 weatherIcon(a,child(0),0,state,side,accent,m,m,side,hero,animated);
 int tempPx=large?(H>=400?64:48):wide?40:28;
 const auto* heroFont=(const lv_font_t*)a->theme_font(tempPx);
 int tempH=heroFont?lv_font_get_line_height(heroFont)+4:(wide?52:36);
 const auto* conditionFont=(const lv_font_t*)a->theme_font(titlePx);
 int conditionH=conditionFont?lv_font_get_line_height(conditionFont)+4:titlePx+8;
 int heroY=m+mx(0,(hero-tempH-conditionH)/2);
 text(a,child(1),temp,tempPx,t.text,tx,heroY,tw,tempH);
 text(a,child(2),condition(state),titlePx,t.text,tx,heroY+tempH,tw,conditionH);
 if(detail&&hero>=90)text(a,child(3),name,titlePx,t.muted,tx,m+74,tw,titlePx+6);
 int y=m+hero+(large?8:4),cols=W>=500?3:2,gap=large?16:6,cw=mx(1,(W-(cols-1)*gap)/cols);
 int labelPx=large?16:W>=650?14:12,valuePx=large?24:W>=650?20:14;
 const auto* labelFont=(const lv_font_t*)a->theme_font(labelPx);
 const auto* valueFont=(const lv_font_t*)a->theme_font(valuePx);
 int labelH=labelFont?lv_font_get_line_height(labelFont)+3:labelPx+6;
 int valueH=valueFont?lv_font_get_line_height(valueFont)+4:valuePx+8;
 int rh=labelH+valueH+4;
 if(H<120){labelPx=12;valuePx=14;labelH=16;valueH=20;rh=38;}
 // Spread rows vertically on larger cards, without reserving half for the hero.
 unsigned available=0;
 for(const auto& metric:metrics){char val[64];if(attribute(a,metric.key,val,sizeof(val)))++available;}
 int rows=mx(1,(available+cols-1)/cols);
 int space=m+H-y;
 if(space>=rows*rh)rh=mn(large?88:72,space/rows);
 unsigned shown=0;
 for(unsigned i=0;i<sizeof(metrics)/sizeof(metrics[0]);++i){
  char val[64];if(!ok||!attribute(a,metrics[i].key,val,sizeof(val)))continue;
  int yy=y+(shown/cols)*rh;if(yy+rh>m+H)break;
  int xx=m+(shown%cols)*(cw+gap);
  text(a,child(4+shown*2),metrics[i].title,labelPx,t.muted,xx,yy,cw,labelH);
  text(a,child(5+shown*2),val,valuePx,t.text,xx,yy+labelH,cw,valueH);++shown;
 }
 a->exchange_call(TACTULA_X_RENDER_DONE);
}
}
extern "C" void app_main(int argc,char** argv){
 if(argc!=1||!argv||!argv[0])return;
 auto* a=(const tactula_native_api*)argv[0];if(a->abi!=TACTULA_NATIVE_ABI||a->size<sizeof(*a)||!a->exchange)return;
 auto& x=*a->exchange;
 if(a->event==TACTULA_NATIVE_START){
  put(x.entity,sizeof(x.entity),"weather");put(x.title,sizeof(x.title),"Weather entities");x.width=8;
  if(a->exchange_call(TACTULA_X_SETTING_ENTITY))return;
  put(x.module,sizeof(x.module),"weather-plus");put(x.widget,sizeof(x.widget),"dashboard");
  put(x.title,sizeof(x.title),"Weather Plus");put(x.icon,sizeof(x.icon),"mdi:weather-partly-cloudy");
  x.width=3;x.height=2;x.has_progress=0;
  if(a->exchange_call(TACTULA_X_REGISTER)||a->exchange_call(TACTULA_X_RENDER_PERSISTENT))return;
  // Current conditions must recover when HA state arrives after the initial render.
  x.width=250;a->exchange_call(TACTULA_X_RENDER_INTERVAL);
  option(a,"animate","Animate weather icons","On|Off","On");
  option(a,"icon_colour","Weather icon colour","@color","auto");
  x.value[0]=0;a->exchange_call(TACTULA_X_DETAIL_REGISTER);
  registerExtra(a,"hourly","Hourly forecast","mdi:weather-partly-cloudy",4,2);
  registerExtra(a,"daily","Daily forecast","mdi:weather-partly-cloudy",4,2);
  registerExtra(a,"wind","Wind & conditions","mdi:weather-windy",2,2);
  put(x.entity,sizeof(x.entity),"homeassistant");put(x.title,sizeof(x.title),"Weather Plus");a->exchange_call(TACTULA_X_MENU);
  put(x.widget,sizeof(x.widget),"popup");put(x.title,sizeof(x.title),"Weather popup");put(x.value,sizeof(x.value),"Choose which sections appear when tapping Weather Plus.");a->exchange_call(TACTULA_X_CARD);
  popupField(a,"forecast_entity","Forecast weather entity","weather_entity","");
  popupField(a,"popup_colour","Popup icon colour","color","auto");
  popupField(a,"popup_hourly","Show hourly forecast","checkbox","1");
  popupField(a,"popup_daily","Show daily forecast","checkbox","1");
  popupField(a,"popup_conditions","Show detailed conditions","checkbox","1");
  popupField(a,"popup_hours","Hourly forecast entries","select","6","3|4|5|6");
  popupField(a,"popup_days","Daily forecast entries","select","6","3|4|5|6");
 }else if(a->event==TACTULA_NATIVE_RENDER){
  if(!strcmp(x.widget,"hourly"))forecastRender(a,false);
  else if(!strcmp(x.widget,"daily"))forecastRender(a,true);
  else if(!strcmp(x.widget,"wind"))windRender(a);
  else render(a);
 }
}
