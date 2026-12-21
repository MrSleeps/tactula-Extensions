#include "tactula_module_sdk.h"
#include "../../sdk/helpers/camera_snapshot.h"
#include <Arduino.h>
#include <lvgl.h>
#include <esp_heap_caps.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
using namespace camera;
Schedule schedule{};
struct Job {
  uint32_t token=0;
  Size size{};
  uint16_t* pixels=nullptr;
  char entity[64]{};
  uint32_t captured=0;
  bool discard=false,ahead=false;
} job, warm; // at most one completed speculative frame across the module

constexpr unsigned imageIndex=0,titleIndex=1,statusIndex=2,markerIndex=3,hitIndex=4;
constexpr uint32_t openAction=1,cycleAction=2;
constexpr unsigned cycleSlots=8;
constexpr const char* cycleWidget="camera-cycle";
constexpr const char* cycleListKey="c";
struct CameraList {
  char ids[cycleSlots][64]{};
  unsigned count=0;
  int find(const char* entity) const {
    for(unsigned i=0;i<count;++i)if(!strcmp(ids[i],entity))return int(i);
    return -1;
  }
};


void put(char* dst,size_t n,const char* src){strlcpy(dst,src,n);}
int larger(int x,int y){return x>y?x:y;}
void show(lv_obj_t* obj,bool yes){
  if(yes)lv_obj_remove_flag(obj,LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(obj,LV_OBJ_FLAG_HIDDEN);
}
void text(lv_obj_t* obj,const char* value){
  if(strcmp(lv_label_get_text(obj),value))lv_label_set_text(obj,value);
}
void place(lv_obj_t* obj,int x,int y,int w,int h){
  lv_obj_set_pos(obj,x,y);lv_obj_set_size(obj,larger(1,w),larger(1,h));
}
void label(const tactula_native_api* a,lv_obj_t* obj,const char* value,int font,uint32_t colour){
  const auto* f=static_cast<const lv_font_t*>(a->theme_font(font));
  if(f)lv_obj_set_style_text_font(obj,f,0);
  lv_obj_set_style_text_color(obj,lv_color_hex(colour),0);
  text(obj,value);
}
void readCycleList(const tactula_native_api* a,CameraList& list){
  auto& x=*a->exchange;
  for(unsigned i=0;i<cycleSlots;++i){
    put(x.entity,sizeof(x.entity),cycleListKey);x.selection_index=i;
    if(!a->exchange_call(TACTULA_X_WIDGET_ENTITY_AT) && validEntity(x.value) && list.find(x.value)<0)
      put(list.ids[list.count++],sizeof(list.ids[0]),x.value);
  }
}
uint32_t cycleInterval(const tactula_native_api* a){
  auto& x=*a->exchange;
  put(x.entity,sizeof(x.entity),"cycle_interval");
  if(!a->exchange_call(TACTULA_X_WIDGET_OPTION_READ)){
    const unsigned seconds=unsigned(strtoul(x.value,nullptr,10));
    if(seconds==5||seconds==10||seconds==15||seconds==30||seconds==60)return seconds*1000;
  }
  return 10000;
}
void release(Job& capture){
  if(capture.pixels)heap_caps_free(capture.pixels);
  capture=Job{};
}
bool matches(const Job& capture,const Surface& s,const char* entity){
  return capture.token==s.token && !capture.discard && !strcmp(capture.entity,entity);
}
void applyFrame(const tactula_native_api* a,Surface& s,lv_obj_t* image,const Job& capture,uint32_t now){
  if(a->image_set_rgb565(image,capture.pixels,capture.size.w,capture.size.h)==0){
    s.shown=capture.size;s.hasFrame=true;s.frame=capture.captured;s.failed=false;
    // The dwell is measured from display, not from when the next image was fetched.
    if(s.cycling&&!s.cycleShown){s.cycleShown=true;s.cycleShownAt=now;}
  }else{s.failed=true;s.attempt=now;}
}
void poll(const tactula_native_api* a,Surface* s,lv_obj_t* image,uint32_t now){
  if(!job.token)return;
  if(!s || job.token!=s->token || !s->eligible || !equal(s->wanted,job.size) ||
     (!job.ahead && strcmp(s->entity,job.entity)))job.discard=true;
  const int result=a->camera_poll(job.pixels,job.size.pixels());
  if(!result)return;
  if(s && s->token==job.token && !job.discard){
    job.captured=now;
    if(job.ahead){
      // A speculative failure is not a failure of the currently displayed camera.
      if(result==1 && !warm.token){warm=job;job.pixels=nullptr;}
    }else if(result==1)applyFrame(a,*s,image,job,now);
    else{s->failed=true;s->attempt=now;}
  }
  release(job);
}
void expireWarm(uint32_t now){
  if(!warm.token)return;
  auto* owner=schedule.find(warm.token);
  if(!owner || !owner->visible(now) || elapsed(now,warm.captured,prefetchMaxAgeMs))release(warm);
}
void drain(const tactula_native_api* a,uint32_t now){
  expireWarm(now);
  if(!job.token)return;
  auto* owner=schedule.find(job.token);
  if(job.discard || !owner || !owner->visible(now))poll(a,nullptr,nullptr,now);
}
void discardAhead(Surface& s){
  if(warm.token==s.token)release(warm);
  if(job.token==s.token && job.ahead)job.discard=true;
  s.prefetchAttempted=false;
}
void validateAhead(Surface& s,const char* next){
  if(warm.token==s.token && strcmp(warm.entity,next)){
    release(warm);s.prefetchAttempted=false;
  }
  if(job.token==s.token && job.ahead && !job.discard && strcmp(job.entity,next)){
    job.discard=true;s.prefetchAttempted=false;
  }
}
bool psramRoom(const tactula_native_api* a,size_t bytes){
  auto& x=*a->exchange;
  put(x.entity,sizeof(x.entity),"psram");
  return !a->exchange_call(TACTULA_X_DEVICE_INFO) && x.width>=3*bytes+1024u*1024u && x.height>=bytes;
}
void start(const tactula_native_api* a,Surface& s,uint32_t now,const char* target=nullptr){
  const bool ahead=target!=nullptr;
  if(ahead){s.prefetchAttempted=true;schedule.markRequest(now);}
  else{schedule.start(s,now);target=s.entity;}
  const size_t bytes=s.wanted.pixels()*sizeof(uint16_t);
  // PSRAM only; leave space for worker output, host image copy and firmware.
  auto& x=*a->exchange;
  put(x.entity,sizeof(x.entity),"internal_ram");
  if(a->exchange_call(TACTULA_X_DEVICE_INFO) || x.width<64u*1024u || x.height<16u*1024u){
    if(!ahead)s.failed=true;
    return;
  }
  if(!psramRoom(a,bytes)){
    // Never let speculation force a foreground request to fail its headroom check.
    if(ahead)return;
    if(!warm.token){s.failed=true;return;}
    release(warm);
    if(!psramRoom(a,bytes)){s.failed=true;return;}
  }
  auto* pixels=static_cast<uint16_t*>(heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  if(!pixels){if(!ahead)s.failed=true;return;}
  if(a->camera_request(target,s.wanted.w,s.wanted.h)){
    heap_caps_free(pixels);if(!ahead)s.failed=true;return;
  }
  if(!ahead)s.failed=false;
  job.token=s.token;job.size=s.wanted;job.pixels=pixels;job.ahead=ahead;
  put(job.entity,sizeof(job.entity),target);
}
void clear(const tactula_native_api* a,Surface& s,lv_obj_t* image){
  if(s.hasFrame)a->image_set_rgb565(image,nullptr,0,0);
  s.hasFrame=false;s.shown={};
}
void changeCamera(const tactula_native_api* a,Surface& s,lv_obj_t* image,const char* entity,uint32_t now){
  if(!strcmp(s.entity,entity))return;
  clear(a,s,image);
  bool promoted=false;
  if(job.token==s.token){
    // A slow prefetch can become the foreground request for exactly its intended
    // camera. Never attach a different camera's in-flight result to the new title.
    if(job.ahead && matches(job,s,entity)){job.ahead=false;promoted=true;}
    else job.discard=true;
  }
  if(warm.token==s.token && !matches(warm,s,entity))release(warm);
  put(s.entity,sizeof(s.entity),entity);
  s.attempted=promoted;s.attempt=now;s.failed=false;s.cycleStarted=now;s.cycleShown=false;
  s.advanceCycle=false;s.prefetchAttempted=false;
}
void render(const tactula_native_api* a){
  auto* root=static_cast<lv_obj_t*>(a->render_parent);
  if(!root){a->exchange_call(TACTULA_X_RENDER_DONE);return;}
  const bool create=a->render_phase==TACTULA_RENDER_CREATE || a->render_phase==TACTULA_RENDER_REPAINT;
  const bool cycle=!strcmp(a->exchange->widget,cycleWidget);
  const bool detail=a->exchange_call(TACTULA_X_DETAIL_CONTEXT)==0;
  if(create){
    auto* image=lv_image_create(root);
    show(image,false);
    for(unsigned i=0;i<3;++i){
      auto* l=lv_label_create(root);lv_label_set_long_mode(l,LV_LABEL_LONG_MODE_DOTS);
      if(i==2){text(l,"0");show(l,false);}
    }
    // Recreated with the persistent surface, not bound to the reused host
    // root: avoids accumulating click handlers on selection changes.
    auto* hit=lv_obj_create(root);
    lv_obj_remove_style_all(hit);
    lv_obj_remove_flag(hit,LV_OBJ_FLAG_SCROLLABLE);
    if(!detail)a->bind_click(hit,cycle?cycleAction:openAction);
    show(hit,!detail);
  }
  if(lv_obj_get_child_count(root)!=5){a->exchange_call(TACTULA_X_RENDER_DONE);return;}
  auto* image=lv_obj_get_child(root,imageIndex);
  auto* title=lv_obj_get_child(root,titleIndex);
  auto* status=lv_obj_get_child(root,statusIndex);
  auto* marker=lv_obj_get_child(root,markerIndex);
  auto* hit=lv_obj_get_child(root,hitIndex);
  tactula_native_theme theme{};theme.size=sizeof(theme);
  if(a->theme_get(&theme)){a->exchange_call(TACTULA_X_RENDER_DONE);return;}

  auto& x=*a->exchange;
  char entity[64]{},name[96]{};
  const uint32_t now=millis();
  expireWarm(now);
  const bool frame=a->render_phase==TACTULA_RENDER_FRAME && lv_obj_is_visible(root);
  uint32_t token=uint32_t(strtoul(lv_label_get_text(marker),nullptr,10));
  Surface* s=schedule.find(token);
  if(!s || s->cycling!=cycle || s->detail!=detail){
    if(s){discardAhead(*s);s->eligible=false;s->demand={};s->token=0;}
    if(token)a->image_set_rgb565(image,nullptr,0,0);
    show(image,false);
    s=schedule.create(now);
    if(s){
      s->detail=detail;s->cycling=cycle;s->cycleStarted=now;
      char value[16];snprintf(value,sizeof(value),"%lu",(unsigned long)s->token);text(marker,value);
    }else text(marker,"0");
  }
  CameraList cycleList{};
  int cycleIndex=-1;uint32_t dwell=10000;
  if(cycle){
    readCycleList(a,cycleList);
    dwell=cycleInterval(a);
    if(s && cycleList.count){
      cycleIndex=cycleList.find(s->entity);
      // No catch-up switches after an invisible period; restart the dwell
      // when the current camera surface becomes visible again.
      if(frame&&!s->visible(now)){
        discardAhead(*s);
        s->cycleStarted=now;
        if(s->cycleShown)s->cycleShownAt=now;
      }
      if(cycleIndex<0){discardAhead(*s);cycleIndex=0;}
      else if(cycleList.count>1){
        const int nextIndex=(cycleIndex+1)%cycleList.count;
        const char* next=cycleList.ids[nextIndex];
        validateAhead(*s,next);
        // Poll speculative work before choosing the next slide, including a
        // result that arrives on the exact rotation frame.
        if(frame && job.ahead && matches(job,*s,next))poll(a,s,image,now);
        if(frame && s->cycleDue(now,dwell)){
          // A slow prefetch gets a short grace period while the current picture
          // and its name remain intact. A manual skip never waits.
          const bool waiting=!s->advanceCycle && !s->failed && s->hasFrame && s->cycleShown &&
            job.ahead && matches(job,*s,next) && !elapsed(now,s->cycleShownAt,dwell+prefetchGraceMs);
          if(!waiting)cycleIndex=nextIndex;
        }
      }else discardAhead(*s);
      put(entity,sizeof(entity),cycleList.ids[cycleIndex]);
      if(frame)s->advanceCycle=false;
    }else if(s)discardAhead(*s);
  }else put(entity,sizeof(entity),x.selection);
  if(s)changeCamera(a,*s,image,entity,now);
  const bool configured=validEntity(entity);
  put(name,sizeof(name),configured?entity+7:(cycle?"Camera cycle":"Cameras"));
  int rc=-1;bool off=false;
  if(configured){
    // Cycle-only cameras come from explicitly configured widget lists,
    // not individual tile subscriptions. Use cached HA name/state when the
    // entity is selected elsewhere; the authenticated snapshot API is the
    // source of truth for cycle-only cameras.
    put(x.selection,sizeof(x.selection),entity);put(x.entity,sizeof(x.entity),entity);
    rc=a->exchange_call(TACTULA_X_HA_STATE);
    if(!rc){
      if(x.title[0])put(name,sizeof(name),x.title);
      off=!strcmp(x.value,"off");
    }else if(cycle){
      for(char* c=name;*c;++c)if(*c=='_')*c=' ';
      if(name[0]>='a'&&name[0]<='z')name[0]-='a'-'A';
      rc=0;
    }
  }
  // Keep the camera name and compact cycle position in the same title line.
  if(cycleIndex>=0 && cycleList.count>1){
    const size_t used=strlen(name);
    snprintf(name+used,sizeof(name)-used,"  (%u/%u)",unsigned(cycleIndex+1),cycleList.count);
  }
  const int w=int(a->render_width),h=int(a->render_height);
  const int pad=w>=600?8:5, font=w>=700?20:14;
  const int line=font+4, top=pad+line+2,bottom=h-pad;
  const int usableW=larger(0,w-2*pad),usableH=larger(0,bottom-top);
  const Size fitted=fitSize(usableW,usableH);
  const int closeReserve=detail?(w>=500?64:44):0;
  place(title,pad,pad,larger(1,usableW-closeReserve),line);
  label(a,title,name,font,theme.title);
  lv_obj_set_style_text_align(status,LV_TEXT_ALIGN_CENTER,0);
  show(title,h>=line+pad);
  place(hit,0,0,w,h);

  const char* message="Camera viewer busy";
  if(s){
    // Only visible periodic frames establish eligibility and start requests.
    if(frame)s->seen=now;
    // Avoid starting a refresh just before rotating to another camera.
    s->skipRefresh=cycle && cycleList.count>1 && s->cycleShown &&
      elapsed(now,s->cycleShownAt,dwell-prefetchLeadMs-requestGapMs);
    const bool ready=configured && !rc && !off && fitted.pixels();
    // Count recently visible surfaces, including newly created ones, so
    // larger dashboard images do not consume the expanded-view reserve.
    s->demand=ready && !detail && lv_obj_is_visible(root)?snapshotSize(fitted):Size{};
    const Size wanted=snapshotSize(fitted,detail?maxDecodeUnits:schedule.previewLimit(now));
    if(!equal(s->wanted,wanted)){
      // Keep a same-camera frame when resolution increases. Downsize
      // promptly to release the preview memory share for the other tiles.
      if(s->shown.pixels()>wanted.pixels())clear(a,*s,image);
      s->wanted=wanted;s->attempted=false;s->failed=false;
      discardAhead(*s);
      if(job.token==s->token)job.discard=true;
    }
    if(!ready || !wanted.pixels()){
      clear(a,*s,image);discardAhead(*s);
      s->attempted=false;s->eligible=false;
      if(cycle && off && configured){
        if(!s->failed)s->attempt=now;
        s->failed=true;
      }else s->failed=false;
      if(job.token==s->token)job.discard=true;
    }else if(frame)s->eligible=true;
    else if(a->render_phase==TACTULA_RENDER_FRAME){
      s->eligible=false;discardAhead(*s);if(job.token==s->token)job.discard=true;
    }
    if(s->hasFrame && elapsed(now,s->frame,staleMs))clear(a,*s,image);
    if(frame && ready && matches(warm,*s,entity)){
      if(equal(warm.size,s->wanted)){
        // Same render callback as the title change: no intermediate blank frame.
        s->attempt=now;s->attempted=true;applyFrame(a,*s,image,warm,now);
        if(s->failed)s->attempted=false; // foreground fallback if host copy failed
      }
      release(warm);
    }
    if(job.token==s->token && frame && !job.ahead)poll(a,s,image,now);
    if(frame){
      drain(a,now);
      if(!job.token){
        const uint32_t nextRequest=schedule.next(now);
        if(nextRequest==s->token)start(a,*s,now);
        // Only speculate when no normal refresh/detail request is due, the
        // current camera is healthy and no other speculative frame is retained.
        else if(!nextRequest && schedule.canRequest(now) && !warm.token && s->cycling &&
                cycleIndex>=0 && cycleList.count>1 && s->eligible && s->hasFrame &&
                s->skipRefresh && elapsed(now,s->cycleShownAt,dwell-prefetchLeadMs) &&
                !s->failed && !s->prefetchAttempted){
          start(a,*s,now,cycleList.ids[(cycleIndex+1)%cycleList.count]);
        }
      }
    }
    if(!configured)message=cycle?"Select cameras in the page designer":"Select a camera in settings";
    else if(rc==1)message="Waiting for Home Assistant";
    else if(rc || off)message=off?"Camera off":"Camera unavailable";
    else if(!wanted.pixels())message="Enlarge tile to view";
    else if(s->failed)message=s->hasFrame?"Snapshot failed - retrying":"Snapshot unavailable - retrying";
    else if(s->hasFrame){
      // Use age rather than a misleading LIVE indicator. An old picture is
      // explicitly identified while the next refresh is queued.
      message=elapsed(now,s->frame,refreshMs*2)?"Older snapshot - refreshing":"";
    }else message=job.token==s->token&&!job.ahead?"Loading snapshot...":"Waiting for snapshot...";
    show(image,s->hasFrame);
    if(s->hasFrame){
      // Keep the object at the decoded image's native size and scale around
      // its centre, as the firmware's own media-art renderer does. The
      // displayed rectangle stays 16:9 even with a reduced decode budget.
      place(image,(w-s->shown.w)/2,top+larger(0,(usableH-s->shown.h)/2),s->shown.w,s->shown.h);
      lv_image_set_scale(image,fitScale(fitted,s->shown));
    }
  }
  // Healthy pictures need no "Snapshot" footer. Warnings are overlaid
  // on the bottom of the preview; loading/empty messages occupy its centre.
  const bool hasFrame=s && s->hasFrame;
  if(hasFrame && fitted.pixels()){
    const int imageBottom=top+(usableH+fitted.h)/2;
    place(status,(w-fitted.w)/2,larger(top,imageBottom-line),fitted.w,line);
  }else{
    place(status,pad,top+larger(0,(usableH-line)/2),usableW,line);
  }
  lv_obj_set_style_bg_color(status,lv_color_hex(theme.panel),0);
  lv_obj_set_style_bg_opa(status,hasFrame?LV_OPA_80:LV_OPA_TRANSP,0);
  label(a,status,message,font,hasFrame?theme.text:theme.muted);
  show(status,*message && usableH>=line);
  a->exchange_call(TACTULA_X_RENDER_DONE);
}
void setup(const tactula_native_api* a){
  auto& x=*a->exchange;
  put(x.entity,sizeof(x.entity),"camera");put(x.title,sizeof(x.title),"Cameras");x.width=16;
  if(a->exchange_call(TACTULA_X_SETTING_ENTITY))return;
  put(x.module,sizeof(x.module),"cameras");put(x.widget,sizeof(x.widget),"camera");
  put(x.title,sizeof(x.title),"Camera");put(x.icon,sizeof(x.icon),"mdi:cctv");
  x.width=2;x.height=2;x.has_progress=0;
  if(a->exchange_call(TACTULA_X_REGISTER)||a->exchange_call(TACTULA_X_RENDER_PERSISTENT))return;
  x.width=1000;
  if(a->exchange_call(TACTULA_X_RENDER_INTERVAL))return;
  x.value[0]=0;a->exchange_call(TACTULA_X_DETAIL_REGISTER);
  // Old firmware still receives the original single-camera widget. Do not
  // advertise a cycle that its designer cannot configure.
  put(x.entity,sizeof(x.entity),"capabilities");
  if(a->exchange_call(TACTULA_X_DEVICE_INFO)||!(x.width&TACTULA_CAP_WIDGET_ENTITY_LIST))return;

  put(x.module,sizeof(x.module),"cameras");put(x.widget,sizeof(x.widget),cycleWidget);
  put(x.title,sizeof(x.title),"Camera cycle");put(x.icon,sizeof(x.icon),"mdi:cctv");
  x.width=2;x.height=2;x.has_progress=0;
  if(a->exchange_call(TACTULA_X_REGISTER)||a->exchange_call(TACTULA_X_RENDER_PERSISTENT))return;
  x.width=1000;if(a->exchange_call(TACTULA_X_RENDER_INTERVAL))return;
  put(x.entity,sizeof(x.entity),cycleListKey);
  put(x.title,sizeof(x.title),"Cameras");x.width=cycleSlots;
  if(a->exchange_call(TACTULA_X_WIDGET_ENTITY_LIST))return;
  put(x.entity,sizeof(x.entity),"cycle_interval");
  put(x.title,sizeof(x.title),"Cycle interval (seconds)");
  put(x.secondary,sizeof(x.secondary),"5|10|15|30|60");put(x.value,sizeof(x.value),"10");
  a->exchange_call(TACTULA_X_WIDGET_OPTION);


}
void resetModule(){
  release(job);release(warm);schedule.reset();
}
void action(const tactula_native_api* a){
  if(a->action_id==cycleAction && !strcmp(a->exchange->widget,cycleWidget)){
    auto* root=static_cast<lv_obj_t*>(a->render_parent);
    if(!root||lv_obj_get_child_count(root)!=5)return;
    const auto* marker=lv_label_get_text(lv_obj_get_child(root,markerIndex));
    auto* s=schedule.find(uint32_t(strtoul(marker,nullptr,10)));
    if(s&&s->cycling&&!s->detail)s->advanceCycle=true;
    return;
  }
  if(a->action_id==openAction && !strcmp(a->exchange->widget,"camera") && validEntity(a->exchange->selection) &&
     a->exchange_call(TACTULA_X_DETAIL_CONTEXT)!=0){
    put(a->exchange->widget,sizeof(a->exchange->widget),"camera");
    a->exchange_call(TACTULA_X_DETAIL_OPEN);
  }
}
}
extern "C" void app_main(int argc,char** argv){
  if(argc!=1||!argv||!argv[0])return;
  const auto* a=reinterpret_cast<const tactula_native_api*>(argv[0]);
  if(a->abi!=TACTULA_NATIVE_ABI ||
     a->size<offsetof(tactula_native_api,theme_font)+sizeof(a->theme_font) ||
     !a->exchange||!a->exchange_call||!a->bind_click||!a->camera_request||
     !a->camera_poll||!a->image_set_rgb565||!a->theme_get||!a->theme_font)return;
  if(a->event==TACTULA_NATIVE_START){resetModule();setup(a);}
  else if(a->event==TACTULA_NATIVE_RENDER)render(a);
  else if(a->event==TACTULA_NATIVE_TICK)drain(a,millis());
  else if(a->event==TACTULA_NATIVE_STOP)resetModule();
  else if(a->event==TACTULA_NATIVE_ACTION)action(a);
}
