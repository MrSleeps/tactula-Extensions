// Clock Studio: original procedural clock artwork, no board-specific code.
#include "tactula_module_sdk.h"
#include "lvgl.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

namespace {
int mn(int a,int b){return a<b?a:b;}
int mx(int a,int b){return a>b?a:b;}
void put(char* dest,size_t n,const char* s){strlcpy(dest,s,n);}
void option(const tactula_native_api* a,const char* key,const char* label,const char* values,const char* initial){
 auto& x=*a->exchange;put(x.entity,sizeof(x.entity),key);put(x.title,sizeof(x.title),label);
 put(x.secondary,sizeof(x.secondary),values);put(x.value,sizeof(x.value),initial);
 a->exchange_call(TACTULA_X_WIDGET_OPTION);
}
void read(const tactula_native_api* a,const char* key,char* dst,size_t n,const char* fallback){
 auto& x=*a->exchange;put(x.entity,sizeof(x.entity),key);
 put(dst,n,a->exchange_call(TACTULA_X_WIDGET_OPTION_READ)==0?x.value:fallback);
}
bool eq(const char* a,const char* b){return strcmp(a,b)==0;}
lv_obj_t* rect(lv_obj_t* p){auto* o=lv_obj_create(p);lv_obj_remove_style_all(o);lv_obj_remove_flag(o,(lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_CLICKABLE));return o;}
lv_obj_t* label(lv_obj_t* p){auto* o=lv_label_create(p);lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE);lv_label_set_long_mode(o,LV_LABEL_LONG_MODE_CLIP);return o;}
void box(lv_obj_t* o,int x,int y,int w,int h,uint32_t colour,int radius=0){
 lv_obj_set_pos(o,x,y);lv_obj_set_size(o,mx(1,w),mx(1,h));lv_obj_set_style_bg_color(o,lv_color_hex(colour),0);
 lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);lv_obj_set_style_radius(o,radius,0);
}
void show(lv_obj_t* o,bool yes){if(yes)lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);else lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);}
void text(lv_obj_t* o,const tactula_native_api* a,const char* value,int x,int y,int w,int h,uint32_t colour,int desired){
 const lv_font_t* font=nullptr;
 for(int p=72;p>=12;--p){if(p>desired)continue;if(p!=72&&p!=56&&p!=40&&p!=28&&p!=20&&p!=14&&p!=12)continue;
  const auto* f=(const lv_font_t*)a->theme_font(p);if(f&&lv_font_get_line_height(f)<=h){font=f;break;}}
 if(!font)font=(const lv_font_t*)a->theme_font(12);
 if(font)lv_obj_set_style_text_font(o,font,0);
 lv_obj_set_style_text_color(o,lv_color_hex(colour),0);lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
 lv_obj_set_pos(o,x,y+(h-(font?lv_font_get_line_height(font):12))/2);
 lv_obj_set_width(o,mx(1,w));lv_label_set_text(o,value);
}
// Fixed-point sine, degrees; no libm imports or hardware dependencies.
int sine(int angle){
 angle%=360;if(angle<0)angle+=360;int sign=1;if(angle>=180){angle-=180;sign=-1;}
 int p=angle*(180-angle);return sign*(4*p*1000/(40500-p));
}
void dot(lv_obj_t* o,int cx,int cy,int radius,int angle,int size,uint32_t colour){
 box(o,cx+radius*sine(angle)/1000-size/2,cy-radius*sine(angle+90)/1000-size/2,size,size,colour,size/2);
}
void hand(lv_obj_t* parent,int first,int count,int cx,int cy,int radius,int angle,int thickness,uint32_t colour){
 for(int j=0;j<count;++j){auto* o=lv_obj_get_child(parent,first+j);int step=(radius+count-2)/mx(1,count-1);int size=mx(step+1,thickness-thickness*j/(2*count));dot(o,cx,cy,radius*j/mx(1,count-1),angle,size,colour);}
}
// One drawing surface. The host copies each primitive and owns all callbacks.
bool primitive(const tactula_native_api* a,const char* kind,int x1,int y1,int x2,int y2,uint32_t rgb,int size,int opa=255,const char* value=""){
 auto& x=*a->exchange;put(x.entity,sizeof(x.entity),kind);put(x.value,sizeof(x.value),value);
 snprintf(x.secondary,sizeof(x.secondary),"%d,%d,%d,%d",x1,y1,x2,y2);
 x.width=rgb;x.height=size;x.progress=opa;
 return a->exchange_call(TACTULA_X_DRAW_ADD)==0;
}
void stroke(const tactula_native_api* a,int cx,int cy,int from,int to,int angle,int width,uint32_t colour,int opa=255){
 primitive(a,"line",cx+from*sine(angle)/1000,cy-from*sine(angle+90)/1000,
   cx+to*sine(angle)/1000,cy-to*sine(angle+90)/1000,colour,width,opa);
}
bool vectorAnalogue(const tactula_native_api* a,int style,int hour,int minute,int second,int ms,bool valid,bool seconds,bool dated,bool smooth,int dialOpacity,uint32_t fg,uint32_t accent,uint32_t surface,const char* day,uint32_t face,uint32_t ink,uint32_t hands,uint32_t secondInk,uint32_t hubInk,uint32_t dateInk){
 if(a->exchange_call(TACTULA_X_DRAW_BEGIN))return false;
 int w=a->render_width,h=a->render_height,footer=dated||!valid?20:0;
 int d=mn(w-8,h-footer-8),r=mx(1,d/2),cx=w/2,cy=(h-footer)/2;
 const bool classic=style==0;

 if(dialOpacity>0)primitive(a,"rect",cx-r,cy-r,cx+r,cy+r,face,r,dialOpacity);
 // 60 radial ticks on the traditional dial, twelve long indices on modern.
 for(int j=0;j<60;++j){
   bool hourMark=j%5==0;if(!classic&&!hourMark)continue;
   int outer=r-mx(5,d/22),inner=outer-(hourMark?mx(5,d/13):mx(2,d/32));
   stroke(a,cx,cy,inner,outer,j*6,hourMark?mx(2,d/65):1,ink,hourMark?255:150);
 }
 if(classic&&d>=90)for(int j=0;j<4;++j){
   char n[4];snprintf(n,sizeof(n),"%d",j?j*3:12);
   int rr=r-mx(19,d/6),xx=cx+rr*sine(j*90)/1000,yy=cy-rr*sine(j*90+90)/1000;
   primitive(a,"text",xx-14,yy-9,xx+14,yy+9,ink,14,255,n);
 }
 if(valid){
   stroke(a,cx,cy,-r/10,r*49/100,(hour%12)*30+minute/2,mx(3,d/22),hands);
   stroke(a,cx,cy,-r/12,r*75/100,minute*6+second/10,mx(2,d/34),hands);
   if(seconds)stroke(a,cx,cy,-r/5,r*83/100,second*6+(smooth?ms*6/1000:0),mx(1,d/85),secondInk);
 }
 int hub=mx(3,d/40);primitive(a,"rect",cx-hub,cy-hub,cx+hub,cy+hub,hubInk,hub);
 if(footer)primitive(a,"text",0,h-footer,w-1,h-1,dateInk,14,255,day);
 return a->exchange_call(TACTULA_X_DRAW_END)==0;
}
void createFace(lv_obj_t* p,int style){
 if(style==2){for(int i=0;i<6;++i){rect(p);label(p);rect(p);}label(p);label(p);label(p);label(p);}
 else if(style==3){for(int i=0;i<42;++i)rect(p);for(int i=0;i<4;++i)rect(p);label(p);label(p);}
 else {label(p);label(p);label(p);}
}
const char* hourWord(int h){
 switch(h%12){case 0:return "TWELVE";case 1:return "ONE";case 2:return "TWO";case 3:return "THREE";case 4:return "FOUR";case 5:return "FIVE";case 6:return "SIX";case 7:return "SEVEN";case 8:return "EIGHT";case 9:return "NINE";case 10:return "TEN";default:return "ELEVEN";}
}
const char* minuteWord(int m){
 switch(m){case 5:return "FIVE";case 10:return "TEN";case 15:return "QUARTER";case 20:return "TWENTY";case 25:return "TWENTY FIVE";default:return "HALF";}
}
// Date is formatted from the selected timezone's calendar, not the host zone.
void formatDate(char* out,size_t cap,const char* iso,unsigned weekday,const char* format,bool ordinal){
 int y=0,m=0,d=0;
 if(strlen(iso)!=10){put(out,cap,"Waiting for time");return;}
 y=atoi(iso);m=atoi(iso+5);d=atoi(iso+8);
 if(m<1||m>12||d<1||d>31||weekday>6){put(out,cap,iso);return;}
 const char* months[]={"January","February","March","April","May","June","July","August","September","October","November","December"};
 const char* days[]={"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
 const char* suffix="";
 if(ordinal) suffix=(d%100>=11&&d%100<=13)?"th":d%10==1?"st":d%10==2?"nd":d%10==3?"rd":"th";
 if(eq(format,"long"))snprintf(out,cap,"%s, %d%s %s %d",days[weekday],d,suffix,months[m-1],y);
 else if(eq(format,"weekday"))snprintf(out,cap,"%s, %d%s %s",days[weekday],d,suffix,months[m-1]);
 else if(eq(format,"short"))snprintf(out,cap,"%.3s, %d%s %.3s",days[weekday],d,suffix,months[m-1]);
 else if(eq(format,"written"))snprintf(out,cap,"%d%s %s %d",d,suffix,months[m-1],y);
 else if(eq(format,"iso"))put(out,cap,iso);
 else snprintf(out,cap,"%02d/%02d/%04d",d,m,y);
}
uint32_t colourOption(const tactula_native_api* a,const char* key,uint32_t fallback){
 char value[16];read(a,key,value,sizeof(value),"auto");
 if(strlen(value)!=7||value[0]!='#')return fallback;
 char* end=nullptr;unsigned long rgb=strtoul(value+1,&end,16);
 return end&&!*end?uint32_t(rgb)&0xffffff:fallback;
}
void render(const tactula_native_api* a){
 auto& x=*a->exchange;char face[24],fmt[12],secs[12],date[12],dateFormat[16],ordinal[8],motion[12],zone[16],palette[12],bg[12],dial[12];
 read(a,"face",face,sizeof(face),"modern");read(a,"format",fmt,sizeof(fmt),"system");
 read(a,"seconds",secs,sizeof(secs),"on");read(a,"date",date,sizeof(date),"on");read(a,"date_format",dateFormat,sizeof(dateFormat),"system");read(a,"date_ordinal",ordinal,sizeof(ordinal),"system");
 read(a,"motion",motion,sizeof(motion),"tick");read(a,"zone",zone,sizeof(zone),"local");
 read(a,"palette",palette,sizeof(palette),"theme");read(a,"background",bg,sizeof(bg),"card");read(a,"dial_opacity",dial,sizeof(dial),"auto");
 int style=eq(face,"classic")?0:eq(face,"modern")?1:eq(face,"flip")?2:eq(face,"led")?3:eq(face,"type")?4:5;
 const bool seconds=eq(secs,"on"),dated=eq(date,"on");
 // Old hosts do not support date_format; retain the original short/no-ordinal fallback.
 if(eq(dateFormat,"system")||eq(ordinal,"system")){
  put(x.entity,sizeof(x.entity),"date_format");
  const bool systemValid=a->exchange_call(TACTULA_X_DEVICE_INFO)==0;
  if(eq(dateFormat,"system"))put(dateFormat,sizeof(dateFormat),systemValid?x.value:"short");
  if(eq(ordinal,"system"))put(ordinal,sizeof(ordinal),systemValid&&x.width?"on":"off");
 }
 put(x.entity,sizeof(x.entity),zone);bool valid=a->exchange_call(TACTULA_X_TIME)==0;
 int hour=valid?x.width:0,minute=valid?x.height:0,second=valid?x.progress:0,ms=valid?x.has_progress:0;
 char day[64];if(valid)formatDate(day,sizeof(day),x.value,x.selection_index,dateFormat,eq(ordinal,"on"));else put(day,sizeof(day),"Waiting for time");
 bool twelve=eq(fmt,"12")||(eq(fmt,"system")&&eq(x.unit,"12"));
 int shown=twelve?(hour%12?hour%12:12):hour;
 tactula_native_theme theme{};theme.size=sizeof(theme);if(a->theme_get(&theme))return;
 uint32_t fg=theme.text,accent=a->theme_colour(0x68c4f2),surface=theme.tile;
 if(eq(palette,"amber"))accent=0xffb04f;else if(eq(palette,"red"))accent=0xff6655;else if(eq(palette,"green"))accent=0x6bdca0;
 const uint32_t faceInk=colourOption(a,"dial_colour",style==0?0xe9dfca:surface);
 const uint32_t markInk=colourOption(a,"mark_colour",style==0?0x403a30:accent);
 const uint32_t handInk=colourOption(a,"hand_colour",style==0?0x403a30:fg);
 const uint32_t secondInk=colourOption(a,"second_colour",style==0?0xa93d35:accent);
 const uint32_t hubInk=colourOption(a,"hub_colour",style==0?0xa93d35:accent);
 const uint32_t dateInk=colourOption(a,"date_colour",fg);
 const uint32_t digitInk=colourOption(a,"digit_colour",style==2?0xf4f5f7:style==3?accent:fg);
 const uint32_t panelInk=colourOption(a,"panel_colour",0x30343b);
 // Query live heap and logical display without tying layout to board identity.
 put(x.entity,sizeof(x.entity),"internal_ram");bool low=a->exchange_call(TACTULA_X_DEVICE_INFO)==0&&x.width<24000;
 put(x.entity,sizeof(x.entity),"display");bool large=a->exchange_call(TACTULA_X_DEVICE_INFO)==0&&x.width>=800&&x.height>=800;
 auto* root=(lv_obj_t*)a->render_parent;int w=a->render_width,h=a->render_height;if(!root||w<1||h<1)return;
 if(style<2){
   if(vectorAnalogue(a,style,hour,minute,second,ms,valid,seconds,dated,!low&&eq(motion,"smooth"),eq(bg,"clear")?0:eq(dial,"auto")?(style==0?255:110):atoi(dial)*255/100,fg,accent,surface,day,faceInk,markInk,handInk,secondInk,hubInk,dateInk))
     a->exchange_call(TACTULA_X_RENDER_DONE);
   return;
 }
 bool create=a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT;
 if(create){lv_obj_set_layout(root,LV_LAYOUT_NONE);createFace(root,style);}
 int expected=style==2?22:style==3?48:3;
 if((int)lv_obj_get_child_count(root)!=expected)return;
 lv_obj_set_style_bg_opa(root,LV_OPA_TRANSP,0);
 lv_obj_set_style_border_width(root,0,0);
 if(style==2||style==3){
  const int n=seconds?6:4,gap=4,colon=10,groups=n/2-1;
  const int dateH=dated?22:0,apH=twelve?18:0;
  const int dw=mx(1,mn((w-12-(n-1)*gap-groups*colon)/n,(h-dateH-apH-12)*3/5));
  const int dh=mx(1,mn(h-dateH-apH-8,dw*5/3));
  const int full=n*dw+(n-1)*gap+groups*colon;
  const int left0=(w-full)/2,top=mx(0,(h-dh-dateH-apH-(dated?4:0))/2);
  int digits[6]={shown/10,shown%10,minute/10,minute%10,second/10,second%10};
  const unsigned masks[10]={63,6,91,79,102,109,125,7,127,111};
  for(int i=0;i<6;++i){
   int left=left0+i*(dw+gap)+(i/2)*colon;
   if(style==2){
    for(int j=0;j<3;++j)show(lv_obj_get_child(root,i*3+j),i<n);
    if(i>=n)continue;
    auto* panel=lv_obj_get_child(root,i*3);box(panel,left,top,dw,dh,panelInk,5);
    lv_obj_set_style_bg_grad_dir(panel,LV_GRAD_DIR_NONE,0);
    char v[2]={valid?(char)('0'+digits[i]):'-',0};
    text(lv_obj_get_child(root,i*3+1),a,v,left,top,dw,dh,digitInk,mn(72,dw*3/2));
    box(lv_obj_get_child(root,i*3+2),left,top+dh/2,dw,1,0x10141a);
   }else{
    int t=mx(1,dw/8),g=mx(1,t/3);
    for(int j=0;j<7;++j){
     auto* seg=lv_obj_get_child(root,i*7+j);show(seg,i<n);if(i>=n)continue;
     int xx=left,yy=top,ww=t,hh=mx(1,dh/2-t-g);
     if(j==0||j==3||j==6){xx+=t+g;yy+=j==0?0:j==3?dh-t:dh/2-t/2;ww=mx(1,dw-2*(t+g));hh=t;}
     else{if(j==1||j==2)xx+=dw-t;yy+=j==2||j==4?dh/2+g:t+g;}
     box(seg,xx,yy,ww,hh,digitInk,t/2);
     lv_obj_set_style_bg_opa(seg,valid&&(masks[digits[i]]&(1u<<j))?LV_OPA_COVER:LV_OPA_10,0);
    }
   }
  }
  for(int k=0;k<2;++k){
   int cx=left0+(2*k+2)*dw+(2*k+1)*gap+k*colon+(gap+colon)/2;
   if(style==2){auto* l=lv_obj_get_child(root,18+k);show(l,k<groups);if(k<groups)text(l,a,":",cx-7,top,14,dh,fg,20);}
   else for(int j=0;j<2;++j){auto* o=lv_obj_get_child(root,42+k*2+j);show(o,k<groups);if(k<groups)box(o,cx-2,top+dh*(j+1)/3,4,4,digitInk,2);}
  }
  auto* ap=lv_obj_get_child(root,style==2?20:46);show(ap,twelve);
  if(twelve)text(ap,a,valid?(hour<12?"AM":"PM"):"",0,top+dh,w,apH,fg,14);
  auto* dt=lv_obj_get_child(root,style==2?21:47);show(dt,dated);
  if(dated)text(dt,a,day,0,top+dh+apH+4,w,dateH,dateInk,14);
 }else{
  char main[32];const int footer=dated?22:0,gap=dated?4:0;
  int bottom=0;
  if(style==4){
   if(valid){if(seconds)snprintf(main,sizeof(main),"%02d:%02d:%02d",shown,minute,second);else snprintf(main,sizeof(main),"%02d:%02d",shown,minute);}else put(main,sizeof(main),"--:--");
   const int apH=twelve?18:0,timeH=mx(1,mn(88,h-footer-gap-apH));
   const int top=mx(0,(h-timeH-apH-footer-gap)/2);
   text(lv_obj_get_child(root,0),a,main,0,top,w,timeH,digitInk,mn(72,w/(seconds?5:3)));
   show(lv_obj_get_child(root,1),twelve);
   if(twelve)text(lv_obj_get_child(root,1),a,valid?(hour<12?"AM":"PM"):"",0,top+timeH,w,apH,fg,14);
   bottom=top+timeH+apH;
  }else{
   int rounded=((minute+2)/5)*5;int wordHour=hour+(rounded>=35);if(rounded==60)rounded=0;
   if(rounded==0)put(main,sizeof(main),"O'CLOCK");else if(rounded==30)put(main,sizeof(main),"HALF PAST");else snprintf(main,sizeof(main),"%s %s",minuteWord(rounded>30?60-rounded:rounded),rounded>30?"TO":"PAST");
   const int body=h-footer-gap,firstH=mn(36,body/2),secondH=mn(52,body-firstH-4),top=mx(0,(body-firstH-secondH-4)/2);
   text(lv_obj_get_child(root,0),a,valid?(rounded==0?hourWord(wordHour):main):"WAITING",4,top,w-8,firstH,fg,mn(28,(w-8)*2/mx(1,(int)strlen(main))));
   show(lv_obj_get_child(root,1),true);
   text(lv_obj_get_child(root,1),a,valid?(rounded==0?"O'CLOCK":hourWord(wordHour)):"FOR TIME",4,top+firstH+4,w-8,secondH,accent,40);
   bottom=top+firstH+4+secondH;
  }
  show(lv_obj_get_child(root,2),dated);if(dated)text(lv_obj_get_child(root,2),a,day,0,bottom+gap,w,footer,dateInk,14);
 }
 a->exchange_call(TACTULA_X_RENDER_DONE);
}
}
extern "C" void app_main(int argc,char** argv){
 if(argc!=1||!argv||!argv[0])return;
 auto* a=(const tactula_native_api*)argv[0];if(a->abi!=TACTULA_NATIVE_ABI||a->size<sizeof(*a)||!a->exchange)return;
 auto& x=*a->exchange;
 if(a->event==TACTULA_NATIVE_START){
  put(x.module,sizeof(x.module),"clock-studio");put(x.widget,sizeof(x.widget),"clock");
  put(x.title,sizeof(x.title),"Clock Studio");put(x.icon,sizeof(x.icon),"mdi:clock-outline");x.width=2;x.height=2;
  if(a->exchange_call(TACTULA_X_REGISTER)||a->exchange_call(TACTULA_X_RENDER_PERSISTENT))return;
  x.width=100;a->exchange_call(TACTULA_X_RENDER_INTERVAL);
  option(a,"face","Clock face","classic|modern|flip|led|type|word","modern");
  option(a,"format","Time format","system|12|24","system");option(a,"seconds","Seconds","on|off","on");
  option(a,"date","Show date","on|off","on");option(a,"date_format","Date format","system|long|weekday|short|written|numeric|iso","system");option(a,"date_ordinal","Ordinal dates","system|off|on","system");option(a,"motion","Second hand","tick|smooth","tick");
  option(a,"zone","Time zone (fixed offsets)","local|utc|-480|-300|60|120|330|480|540|600","local");
  option(a,"palette","Accent colour","theme|amber|red|green","theme");option(a,"background","Analogue dial","card|clear","card");option(a,"dial_opacity","Dial opacity","auto|0|20|40|60|80|100","auto");
  option(a,"dial_colour","Analogue dial colour","@color","auto");
  option(a,"mark_colour","Analogue markers and numerals","@color","auto");
  option(a,"hand_colour","Hour and minute hands","@color","auto");
  option(a,"second_colour","Second hand colour","@color","auto");
  option(a,"hub_colour","Centre pin colour","@color","auto");
  option(a,"date_colour","Date colour","@color","auto");
  option(a,"digit_colour","Digital time colour","@color","auto");
  option(a,"panel_colour","Flip panel colour","@color","auto");
 }else if(a->event==TACTULA_NATIVE_RENDER)render(a);
}
