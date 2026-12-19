// Calendar: read-only Home Assistant calendar, native responsive LVGL widgets.
#include "tactula_module_sdk.h"
#include "calendar_dates.h"
#include <Arduino.h>
#include <lvgl.h>
#include <stdio.h>
#include <string.h>
namespace {
using namespace calendar;
constexpr unsigned MAX_ROWS=7, FIRST_ROW=9, FIRST_WEEKDAY=24, FIRST_DAY=31, CHILDREN=73;
constexpr unsigned PREV_MONTH=1,NEXT_MONTH=2,TODAY=3,PREV_PAGE=4,NEXT_PAGE=5,BACK=6,DAY_ACTION=100;
const char* const months[]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
const char* const weekdays[]={"Mon","Tue","Wed","Thu","Fri","Sat","Sun"};
int mn(int a,int b){return a<b?a:b;}int mx(int a,int b){return a>b?a:b;}
void put(char* d,size_t n,const char* s){strlcpy(d,s,n);}
struct Clock {Date day;char now[20];bool h24;};
bool clock(const tactula_native_api* a,Clock& c){
  auto& x=*a->exchange;put(x.entity,sizeof(x.entity),"local");
  if(a->exchange_call(TACTULA_X_TIME))return false;
  c.day=parse(x.value);if(!valid(c.day)||c.day.y<1971||c.day.y>2098)return false;
  snprintf(c.now,sizeof(c.now),"%.10sT%.8s",x.value,x.secondary);c.h24=!strcmp(x.unit,"24");return true;
}
struct State {
  char entity[64];Date month,day;unsigned agendaPage,monthPage;bool dayView;
};
State states[4]{};
State& state(const char* entity,Date now){
  State* freeSlot=nullptr;
  for(auto& s:states){if(!strcmp(s.entity,entity)&&s.entity[0])return s;if(!s.entity[0]&&!freeSlot)freeSlot=&s;}
  if(!freeSlot)freeSlot=&states[0];
  *freeSlot={};put(freeSlot->entity,sizeof(freeSlot->entity),entity);
  freeSlot->month={now.y,now.m,1};freeSlot->day=now;return *freeSlot;
}
struct Event {char start[20],end[20],summary[129],location[129];};
struct Data {
  Event visible[MAX_ROWS];unsigned count,shown,flags,days[42];
  int result;
};
int readEvent(const tactula_native_api* a,Date from,Date to,unsigned index,Event& e,unsigned& count,unsigned& flags){
  auto& x=*a->exchange;x.width=key(from);x.height=key(to);x.selection_index=index;
  int rc=a->exchange_call(TACTULA_X_HA_CALENDAR_EVENTS);
  if(rc==1||rc==-2){count=x.width;flags=x.height;}
  if(rc==1){put(e.start,sizeof(e.start),x.title);put(e.end,sizeof(e.end),x.secondary_title);
    put(e.summary,sizeof(e.summary),x.value);put(e.location,sizeof(e.location),x.secondary);}
  return rc;
}
void readData(const tactula_native_api* a,const Clock& c,State& s,bool month,unsigned rows,Data& data){
  const Date from=month?gridStart(s.month):c.day,to=addDays(from,month?42:14);
  unsigned& page=month?s.monthPage:s.agendaPage;
  // The same range is used for month markers and the selected-day list.
  for(unsigned attempt=0;attempt<2;++attempt){
    memset(&data,0,sizeof(data));unsigned total=0;const unsigned offset=page*rows;
    Date days[42];if(month){days[0]=from;for(unsigned j=1;j<42;++j)days[j]=addDays(days[j-1],1);}
    for(unsigned i=0;i<TACTULA_CALENDAR_MAX_EVENTS;++i){
      Event e{};int rc=readEvent(a,from,to,i,e,total,data.flags);
      if(i==0)data.result=rc;
      if(rc!=1)break;
      if(month)for(unsigned j=0;j<42;++j)if(overlaps(e.start,e.end,days[j]))++data.days[j];
      bool eligible=month?overlaps(e.start,e.end,s.day):upcoming(e.end,c.now);
      if(eligible){if(data.count>=offset&&data.shown<rows)data.visible[data.shown++]=e;++data.count;}
      if(i+1>=total)break;
    }
    if(page&&(!data.count||offset>=data.count)&&data.result!=0&&data.result!=-1){page=0;continue;}
    break;
  }
}
void timeText(const char* stamp,bool h24,char* out,size_t cap){
  if(allDay(stamp)){put(out,cap,"All day");return;}
  int h=(stamp[11]-'0')*10+stamp[12]-'0',m=(stamp[14]-'0')*10+stamp[15]-'0';
  if(h24)snprintf(out,cap,"%02d:%02d",h,m);
  else snprintf(out,cap,"%d:%02d %s",h%12?h%12:12,m,h<12?"am":"pm");
}
void eventMeta(const Event& e,const Clock& c,bool month,Date day,char* out,size_t cap){
  auto start=parse(e.start);char tm[20];timeText(e.start,c.h24,tm,sizeof(tm));
  if(month){
    if(allDay(e.start))put(out,cap,"All day");
    else if(key(start)<key(day))put(out,cap,"Continues");
    else put(out,cap,tm);
  }
  else if(key(start)<key(c.day))put(out,cap,"Ongoing");
  else if(key(start)==key(c.day))snprintf(out,cap,"Today %s",tm);
  else if(valid(start))snprintf(out,cap,"%d %s %s",start.d,months[start.m-1],tm);
  else put(out,cap,tm);
}
void hide(lv_obj_t* root,unsigned i){auto* l=lv_obj_get_child(root,i);if(l)lv_obj_add_flag(l,LV_OBJ_FLAG_HIDDEN);}
void label(const tactula_native_api* a,lv_obj_t* root,unsigned i,const char* value,int font,uint32_t colour,
           int x,int y,int w,int h,bool center=false,uint32_t bg=0,bool filled=false){
  auto* l=lv_obj_get_child(root,i);if(!l)return;
  if(w<=0||h<=0||!value[0]){hide(root,i);return;}
  const auto* f=(const lv_font_t*)a->theme_font(font);if(!f)f=(const lv_font_t*)a->theme_font(14);
  if(f)lv_obj_set_style_text_font(l,f,0);
  lv_obj_set_style_text_align(l,center?LV_TEXT_ALIGN_CENTER:LV_TEXT_ALIGN_LEFT,0);
  lv_obj_set_style_text_color(l,lv_color_hex(colour),0);
  lv_obj_set_style_bg_opa(l,filled?LV_OPA_COVER:LV_OPA_TRANSP,0);
  if(filled){lv_obj_set_style_bg_color(l,lv_color_hex(bg),0);lv_obj_set_style_radius(l,6,0);}
  lv_obj_set_pos(l,x,y);lv_obj_set_size(l,w,h);
  if(strcmp(lv_label_get_text(l),value))lv_label_set_text(l,value);
  lv_obj_remove_flag(l,LV_OBJ_FLAG_HIDDEN);
}
void button(const tactula_native_api* a,lv_obj_t* r,unsigned i,const char* s,const tactula_native_theme& t,
            int x,int y,int w,int h,int px=16){
  label(a,r,i,s,px,t.text,x,y,w,h,true,t.chip,true);
}
uint32_t hash(uint32_t h,const void* ptr,size_t size){
  const auto* bytes=(const unsigned char*)ptr;while(size--){h^=*bytes++;h*=16777619u;}return h;
}
bool needsPaint(const tactula_native_api* a,lv_obj_t* r,const Data& data,const State& s,const Clock& c,const tactula_native_theme& t,bool month,const char* source){
  // Host-owned hidden signature label: independent across tiles and no retained LVGL pointers.
  auto* tag=lv_obj_get_child(r,0);if(!tag)return true;
  uint32_t h=2166136261u;h=hash(h,&data,sizeof(data));h=hash(h,&s,sizeof(s));h=hash(h,&c.day,sizeof(c.day));
  h=hash(h,&c.h24,sizeof(c.h24));h=hash(h,source,strlen(source));h=hash(h,&t,sizeof(t));h=hash(h,&a->render_width,sizeof(a->render_width));
  h=hash(h,&a->render_height,sizeof(a->render_height));h=hash(h,&month,sizeof(month));
  char digest[12];snprintf(digest,sizeof(digest),"%08lx",(unsigned long)h);
  bool changed=strcmp(lv_label_get_text(tag),digest)!=0;
  if(changed)lv_label_set_text(tag,digest);
  return changed||a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_RESIZE||a->render_phase==TACTULA_RENDER_REPAINT;
}
void create(const tactula_native_api* a,lv_obj_t* root,bool month){
  unsigned n=month?CHILDREN:24;
  for(unsigned i=0;i<n;++i){
    auto* l=lv_label_create(root);if(!l)break;
    lv_label_set_long_mode(l,LV_LABEL_LONG_MODE_DOTS);lv_obj_add_flag(l,LV_OBJ_FLAG_HIDDEN);
    if(!a->bind_click)continue;
    unsigned action=0;
    if(i==2)action=PREV_MONTH;else if(i==3)action=NEXT_MONTH;else if(i==4)action=TODAY;
    else if(i==6)action=PREV_PAGE;else if(i==7)action=NEXT_PAGE;else if(i==8)action=BACK;
    else if(i>=FIRST_DAY&&i<FIRST_DAY+42)action=DAY_ACTION+i-FIRST_DAY;
    if(action)a->bind_click(l,action);
  }
}
void hideContent(lv_obj_t* root){for(unsigned i=1;i<lv_obj_get_child_count(root);++i)hide(root,i);}
void agenda(const tactula_native_api* a,lv_obj_t* root,const Clock& c,const State& s,const Data& data,
            const tactula_native_theme& t,int x,int y,int w,int h,int px,unsigned capacity,bool month,const char* source){
  const int head=px+14,footer=px+10;
  if(w<1||h<1)return;
  char heading[100];
  if(month)snprintf(heading,sizeof(heading),"%s %d %s · %s",weekdays[mondayIndex(s.day)],s.day.d,months[s.day.m-1],source);
  else snprintf(heading,sizeof(heading),"%s · Next 14 days",source);
  label(a,root,5,heading,px,t.title,x,y,w,head);
  const int bodyY=y+head,bodyH=mx(1,h-head-footer),rows=mx(1,int(capacity)),rh=mx(1,bodyH/rows);
  if(data.result==0||data.result==-1||!data.count){
    const char* msg=data.result==0?"Loading events…":data.result==-1?"Calendar unavailable":
      (data.flags&TACTULA_CALENDAR_INCOMPLETE)?"No cached events · limited":month?"No events":"No upcoming events";
    label(a,root,FIRST_ROW,msg,px,t.muted,x,bodyY,w,bodyH);
  }else for(unsigned i=0;i<data.shown;++i){
    const auto& e=data.visible[i];char meta[52];eventMeta(e,c,month,s.day,meta,sizeof(meta));
    int yy=bodyY+i*rh;
    char title[261];if(e.location[0]&&w>=350)snprintf(title,sizeof(title),"%s · %s",e.summary,e.location);
    else put(title,sizeof(title),e.summary);
    if(w>=260){
      const int mw=mn(w/2,px*9);
      label(a,root,FIRST_ROW+2*i,meta,px-2,t.muted,x,yy,mw,rh);
      label(a,root,FIRST_ROW+2*i+1,title,px,t.text,x+mw+5,yy,w-mw-5,rh);
    }else{
      int mh=mn(rh/2,px+4);
      label(a,root,FIRST_ROW+2*i,meta,px-2,t.muted,x,yy,w,mh);
      label(a,root,FIRST_ROW+2*i+1,title,px,t.text,x,yy+mh,w,rh-mh);
    }
  }
  const unsigned page=month?s.monthPage:s.agendaPage;
  const unsigned pages=mx(1,(data.count+capacity-1)/capacity);
  const int b=mx(22,px+10),fy=y+h-footer;
  if(data.count>capacity&&page)button(a,root,6,"<",t,x,fy,b,footer,px);
  if(data.count>capacity&&page+1<pages)button(a,root,7,">",t,x+w-b,fy,b,footer,px);
  char status[80]{};
  if(data.result==1||data.result==-2){
    const char* flag=(data.flags&TACTULA_CALENDAR_STALE)?" · Cached":"";
    const char* partial=(data.flags&TACTULA_CALENDAR_INCOMPLETE)?" · Limited":"";
    if(pages>1)snprintf(status,sizeof(status),"%u/%u%s%s",page+1,pages,flag,partial);
    else snprintf(status,sizeof(status),"%u event%s%s%s",data.count,data.count==1?"":"s",flag,partial);
  }
  label(a,root,23,status,px-2,t.muted,x+b+3,fy,w-2*b-6,footer,true);
}
void render(const tactula_native_api* a){
  auto* root=(lv_obj_t*)a->render_parent;if(!root)return;
  auto& x=*a->exchange;bool month=!strcmp(x.widget,"month");
  char entity[64];put(entity,sizeof(entity),x.selection);
  if(a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT)create(a,root,month);
  if(lv_obj_get_child_count(root)<(month?CHILDREN:24)){a->exchange_call(TACTULA_X_RENDER_DONE);return;}
  tactula_native_theme t{};t.size=sizeof(t);if(a->theme_get(&t)){a->exchange_call(TACTULA_X_RENDER_DONE);return;}
  int w=a->render_width,h=a->render_height,m=mx(3,mn(10,mn(w,h)/25)),W=w-2*m,H=h-2*m;
  int px=W>=450?20:W>=210?16:14;
  Clock c{};
  if(strncmp(entity,"calendar.",9)||!clock(a,c)){
    hideContent(root);lv_label_set_text(lv_obj_get_child(root,0),"");
    label(a,root,1,strncmp(entity,"calendar.",9)?"Choose a calendar":"Waiting for clock",px,t.muted,m,m,W,H);
    a->exchange_call(TACTULA_X_RENDER_DONE);return;
  }
  char source[49];put(source,sizeof(source),entity+9);
  put(x.entity,sizeof(x.entity),entity);
  if(!a->exchange_call(TACTULA_X_HA_STATE)&&x.title[0])put(source,sizeof(source),x.title);
  State& s=state(entity,c.day);
  if(W<90||H<60||(month&&(W<220||H<205))){
    hideContent(root);lv_label_set_text(lv_obj_get_child(root,0),"");
    label(a,root,1,month?"Enlarge month tile":"Enlarge agenda tile",px,t.muted,m,m,W,H);
    a->exchange_call(TACTULA_X_RENDER_DONE);return;
  }
  bool split=month&&W>=540&&H>=240;
  bool grid=month&&W>=220&&H>=205&&(split||!s.dayView);
  const int head=px+16,bodyH=mx(1,H-head-3),gap=10;
  const int gridW=split?W*55/100-gap:W,agendaW=split?W-gridW-gap:W;
  const int agendaH=month&&!split?bodyH:H;
  const int rowMin=agendaW>=260?px+10:2*px+10;
  unsigned capacity=mx(1,mn(MAX_ROWS,(agendaH-2*px-24)/rowMin));
  Data data{};readData(a,c,s,month,capacity,data);
  if(!needsPaint(a,root,data,s,c,t,month,source)){a->exchange_call(TACTULA_X_RENDER_DONE);return;}
  hideContent(root);
  if(month){
    const int bw=mx(24,px+12),tw=px*3+12;char title[42];
    snprintf(title,sizeof(title),"%s %d",months[s.month.m-1],s.month.y);
    if(grid){
      button(a,root,2,"<",t,m,m,bw,head-3,px);
      button(a,root,3,">",t,m+gridW-bw,m,bw,head-3,px);
      button(a,root,4,"Today",t,m+gridW-bw-tw-4,m,tw,head-3,px-2);
      label(a,root,1,title,px,t.title,m+bw+4,m,gridW-2*bw-tw-12,head-3,true);
      const int yy=m+head+3,wh=px+5,statusH=split?0:px+5,ch=mx(1,(bodyH-wh-statusH)/6);const Date from=gridStart(s.month);
      for(unsigned i=0;i<7;++i){
        int x1=m+int(i)*gridW/7,x2=m+int(i+1)*gridW/7;
        label(a,root,FIRST_WEEKDAY+i,weekdays[i],px-2,t.muted,x1,yy,x2-x1,wh,true);
      }
      for(unsigned i=0;i<42;++i){
        Date d=addDays(from,int(i));int x1=m+int(i%7)*gridW/7,x2=m+int(i%7+1)*gridW/7;
        const bool selected=key(d)==key(s.day),today=key(d)==key(c.day),inMonth=d.m==s.month.m&&d.y==s.month.y;
        char cell[16];
        if(data.days[i]&&ch>=2*px+6)snprintf(cell,sizeof(cell),"%d\n%u",d.d,data.days[i]);
        else if(data.days[i])snprintf(cell,sizeof(cell),"%d*",d.d);else snprintf(cell,sizeof(cell),"%d",d.d);
        label(a,root,FIRST_DAY+i,cell,px-1,selected?t.text_on:today?t.title:inMonth?t.text:t.muted,
              x1+2,yy+wh+int(i/7)*ch+2,x2-x1-4,ch-4,true,selected?t.button:t.chip,selected||today||data.days[i]);
      }
      if(split)agenda(a,root,c,s,data,t,m+gridW+gap,m,agendaW,H,px,capacity,true,source);
      else {
        const char* msg=data.result==0?"Loading events…":data.result==-1?"Calendar unavailable":
          (data.flags&TACTULA_CALENDAR_INCOMPLETE)?"Limited results":(data.flags&TACTULA_CALENDAR_STALE)?"Cached events":"Tap a date for events";
        label(a,root,23,msg,px-2,t.muted,m,m+H-statusH,W,statusH,true);
      }
    }else{
      const int backW=mn(W/2,px*4+12);
      button(a,root,8,"Month",t,m,m,backW,head-3,px-2);
      button(a,root,4,"Today",t,m+W-tw,m,tw,head-3,px-2);
      agenda(a,root,c,s,data,t,m,m+head,W,bodyH,px,capacity,true,source);
    }
  }else agenda(a,root,c,s,data,t,m,m,W,H,px,capacity,false,source);
  a->exchange_call(TACTULA_X_RENDER_DONE);
}
void action(const tactula_native_api* a){
  auto& x=*a->exchange;const bool month=!strcmp(x.widget,"month");
  char entity[64];put(entity,sizeof(entity),x.selection);if(strncmp(entity,"calendar.",9))return;
  Clock c{};if(!clock(a,c))return;auto& s=state(entity,c.day);
  unsigned& page=month?s.monthPage:s.agendaPage;
  const unsigned id=a->action_id;
  if(id==PREV_PAGE){if(page)--page;}
  else if(id==NEXT_PAGE){if(page<TACTULA_CALENDAR_MAX_EVENTS-1)++page;}
  else if(month&&id==TODAY){s.month={c.day.y,c.day.m,1};s.day=c.day;s.monthPage=0;s.dayView=false;}
  else if(month&&id==BACK)s.dayView=false;
  else if(month&&(id==PREV_MONTH||id==NEXT_MONTH)){
    Date next=monthStep(s.month,id==PREV_MONTH?-1:1);
    if(next.y>=1971&&next.y<=2098){s.month=next;s.day=next;s.monthPage=0;s.dayView=false;}
  }else if(month&&id>=DAY_ACTION&&id<DAY_ACTION+42){
    Date d=addDays(gridStart(s.month),id-DAY_ACTION);s.day=d;s.monthPage=0;s.dayView=true;
  }
}
void reg(const tactula_native_api* a,const char* key,const char* name,unsigned w,unsigned h){
  auto& x=*a->exchange;put(x.module,sizeof(x.module),"calendar");put(x.widget,sizeof(x.widget),key);
  put(x.title,sizeof(x.title),name);put(x.icon,sizeof(x.icon),"mdi:calendar-month");x.width=w;x.height=h;x.has_progress=0;
  if(a->exchange_call(TACTULA_X_REGISTER)||a->exchange_call(TACTULA_X_RENDER_PERSISTENT))return;
  x.width=1000;a->exchange_call(TACTULA_X_RENDER_INTERVAL);
}
}
extern "C" void app_main(int argc,char** argv){
  if(argc!=1||!argv||!argv[0])return;
  const auto* a=(const tactula_native_api*)argv[0];
  if(a->abi!=TACTULA_NATIVE_ABI||a->size<sizeof(*a)||!a->exchange||!a->exchange_call)return;
  auto& x=*a->exchange;
  if(a->event==TACTULA_NATIVE_START){
    put(x.entity,sizeof(x.entity),"capabilities");
    if(a->exchange_call(TACTULA_X_DEVICE_INFO)||!(x.width&TACTULA_CAP_CALENDAR))return;
    for(auto& s:states)s={};
    put(x.entity,sizeof(x.entity),"calendar");put(x.title,sizeof(x.title),"Calendar entities");x.width=4;
    if(a->exchange_call(TACTULA_X_SETTING_ENTITY))return;
    put(x.entity,sizeof(x.entity),"homeassistant");put(x.title,sizeof(x.title),"Calendar");a->exchange_call(TACTULA_X_MENU);
    put(x.widget,sizeof(x.widget),"source");put(x.title,sizeof(x.title),"Calendar");
    put(x.value,sizeof(x.value),"Select a default calendar or choose a different calendar per widget.");a->exchange_call(TACTULA_X_CARD);
    put(x.widget,sizeof(x.widget),"default_calendar");put(x.title,sizeof(x.title),"Default calendar");
    put(x.entity,sizeof(x.entity),"ha_entity");put(x.secondary,sizeof(x.secondary),"calendar");
    x.value[0]=0;x.width=x.height=x.has_progress=0;
    if(a->exchange_call(TACTULA_X_FIELD))return;
    put(x.widget,sizeof(x.widget),"default_calendar");x.entity[0]=0;
    if(a->exchange_call(TACTULA_X_ENTITY_POLICY))return;
    reg(a,"agenda","Calendar agenda",4,3);reg(a,"month","Calendar month",4,4);
  }else if(a->event==TACTULA_NATIVE_RENDER)render(a);
  else if(a->event==TACTULA_NATIVE_ACTION)action(a);
}
