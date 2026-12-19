// Music Assistant quick-launch widget. HA owns playback; no audio or socket here.
#include "tactula_module_sdk.h"
#include <lvgl.h>
#include <stdio.h>
#include <string.h>
#include <Arduino.h>
extern "C" void music_player_main(int,char**);

namespace {
constexpr unsigned slots=4;
void put(char* out,size_t n,const char* value){snprintf(out,n,"%s",value);}
int mn(int a,int b){return a<b?a:b;}
int mx(int a,int b){return a>b?a:b;}
bool field(const tactula_native_api* a,const char* key,char* dest,size_t cap){
 auto& x=*a->exchange;
 put(x.widget,sizeof(x.widget),key);
 dest[0]=0;
 if(a->exchange_call(TACTULA_X_FIELD_READ))return false;
 put(dest,cap,x.value);return true;
}
void key(char* out,size_t n,unsigned i,const char* suffix){snprintf(out,n,"preset%u_%s",i+1,suffix);}
bool validUri(const char* uri){
 // Require explicit provider URI; do not silently play an ambiguous search.
 const char* sep=strstr(uri,"://");
 if(!sep||sep==uri||!sep[3])return false;
 for(const char* p=uri;p<sep;++p)if(!((*p>='a'&&*p<='z')||(*p>='0'&&*p<='9')||*p=='_'||*p=='-'))return false;
 if(!strcmp(uri,"http")||!strncmp(uri,"http://",7)||!strncmp(uri,"https://",8))return false;
 for(const char* p=uri;*p;++p)if((unsigned char)*p<=32||*p=='"'||*p=='\\')return false;
 return true;
}
bool payload(const char* uri,char* out,size_t cap){
 if(!validUri(uri))return false;
 int n=snprintf(out,cap,"{\"media_id\":\"%s\"}",uri);
 return n>0&&size_t(n)<cap;
}
bool selected(const char* id){return !strncmp(id,"media_player.",13)&&id[13];}
bool player(const tactula_native_api* a,char* title,size_t cap,char* state,size_t stateCap){
 auto& x=*a->exchange;
 title[0]=state[0]=0;
 if(!selected(x.selection))return false;
 put(x.entity,sizeof(x.entity),x.selection);
 if(a->exchange_call(TACTULA_X_HA_STATE))return false;
 put(title,cap,x.title);put(state,stateCap,x.value);
 return strcmp(state,"unavailable")&&strcmp(state,"unknown");
}
void text(const tactula_native_api* a,lv_obj_t* l,const char* s,int size,uint32_t rgb){
 const auto* f=(const lv_font_t*)a->theme_font(size);
 if(f)lv_obj_set_style_text_font(l,f,0);
 lv_obj_set_style_text_color(l,lv_color_hex(rgb),0);
 if(strcmp(lv_label_get_text(l),s))lv_label_set_text(l,s);
}
void place(lv_obj_t* o,int x,int y,int w,int h){
 lv_obj_set_pos(o,x,y);lv_obj_set_size(o,mx(1,w),mx(1,h));
 if(w<=0||h<=0)lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);else lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);
}
void render(const tactula_native_api* a){
 auto* root=(lv_obj_t*)a->render_parent;if(!root)return;
 if(a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT){
  for(unsigned i=0;i<2;++i){auto* l=lv_label_create(root);lv_label_set_long_mode(l,LV_LABEL_LONG_MODE_DOTS);}
  for(unsigned i=0;i<slots;++i){
   auto* b=lv_obj_create(root);lv_obj_remove_style_all(b);lv_obj_remove_flag(b,LV_OBJ_FLAG_SCROLLABLE);
   lv_obj_add_flag(b,LV_OBJ_FLAG_CLICKABLE);
   auto* l=lv_label_create(b);lv_label_set_long_mode(l,LV_LABEL_LONG_MODE_DOTS);
   auto* hint=lv_label_create(b);lv_label_set_long_mode(hint,LV_LABEL_LONG_MODE_DOTS);
   lv_obj_remove_flag(l,LV_OBJ_FLAG_CLICKABLE);lv_obj_remove_flag(hint,LV_OBJ_FLAG_CLICKABLE);
   a->bind_click(b,1+i);
  }
 }
 if(lv_obj_get_child_count(root)<2+slots){a->exchange_call(TACTULA_X_RENDER_DONE);return;}
 tactula_native_theme t{};t.size=sizeof(t);
 if(a->theme_get(&t)){a->exchange_call(TACTULA_X_RENDER_DONE);return;}
 auto& x=*a->exchange;
 char name[49],state[32],now[129]{};
 bool configured=selected(x.selection),ready=player(a,name,sizeof(name),state,sizeof(state));
 if(ready){
  put(x.entity,sizeof(x.entity),x.selection);put(x.widget,sizeof(x.widget),"title");
  if(!a->exchange_call(TACTULA_X_HA_MEDIA_ATTRIBUTE))put(now,sizeof(now),x.value);
 }
 int w=a->render_width,h=a->render_height,m=mx(3,mn(14,mn(w,h)/15)),W=mx(1,w-2*m),H=mx(1,h-2*m);
 int px=W>=350?20:14,header=px+5,gap=mx(3,mn(10,W/35));
 auto* heading=lv_obj_get_child(root,0);auto* info=lv_obj_get_child(root,1);
 text(a,heading,ready&&name[0]?name:"Music Assistant",px,t.title);place(heading,m,m,W,header);
 const char* detail=!configured?"Choose a Music Assistant player":!ready?"Player unavailable":now[0]?now:"Choose a preset";
 text(a,info,detail,14,t.muted);
 bool showInfo=H>=105;
 place(info,m,m+header,W,showInfo?19:0);
 int y=m+header+(showInfo?19:0)+gap,room=m+H-y;
 int cols=W>=135?2:1,rows=(slots+cols-1)/cols;
 int bw=(W-gap*(cols-1))/cols,bh=(room-gap*(rows-1))/rows;
 for(unsigned i=0;i<slots;++i){
  char k[24],label[129],uri[129],json[129],fallback[24];
  key(k,sizeof(k),i,"name");field(a,k,label,sizeof(label));
  key(k,sizeof(k),i,"uri");field(a,k,uri,sizeof(uri));
  snprintf(fallback,sizeof(fallback),"Preset %u",i+1);
  auto* b=lv_obj_get_child(root,i+2);auto* l=lv_obj_get_child(b,0);
  auto* hint=lv_obj_get_child(b,1);
  const bool valid=payload(uri,json,sizeof(json)),enabled=ready&&valid;
  const uint32_t accent=a->theme_colour(0x48A5FF);
  const char* status=!uri[0]?"Set media URI in web settings":!valid?"Invalid or too long URI":!ready?"Player unavailable":"Tap to play";
  if(enabled)lv_obj_remove_state(b,LV_STATE_DISABLED);else lv_obj_add_state(b,LV_STATE_DISABLED);
  place(b,m+(i%cols)*(bw+gap),y+(i/cols)*(bh+gap),bw,bh>=16?bh:0);
  lv_obj_set_style_radius(b,10,0);lv_obj_set_style_bg_color(b,lv_color_hex(enabled?t.button:t.chip),0);
  lv_obj_set_style_bg_opa(b,enabled?LV_OPA_COVER:LV_OPA_50,0);
  lv_obj_set_style_border_width(b,enabled?2:1,0);
  lv_obj_set_style_border_color(b,lv_color_hex(enabled?accent:t.border),0);
  lv_obj_set_style_border_opa(b,LV_OPA_COVER,0);
  lv_obj_set_style_bg_color(b,lv_color_hex(t.track),LV_STATE_PRESSED);
  const bool twoLines=bh>=px+29;
  const char* title=label[0]&&!validUri(label)?label:fallback;
  // On small widgets show the reason instead of a misleading disabled button.
  text(a,l,!twoLines&&!enabled?status:title,px,enabled?t.text:t.muted);
  lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);
  place(l,4,mx(0,(bh-px-5-(twoLines?19:0))/2),bw-8,px+5);
  text(a,hint,status,14,enabled?accent:t.muted);
  lv_obj_set_style_text_align(hint,LV_TEXT_ALIGN_CENTER,0);
  place(hint,4,mx(0,(bh-px-24)/2)+px+5,bw-8,twoLines?19:0);
 }
 a->exchange_call(TACTULA_X_RENDER_DONE);
}
#if TACTULA_MUSIC_LIBRARY_SDK
// Compare local style coordinates, not screen coordinates (which scroll).
// Avoid invalidating a settled list's layout on every 500 ms frame.
void browserPlace(lv_obj_t* o,int x,int y,int w,int h){
#if TACTULA_MUSIC_SCROLL_SDK
 if(lv_obj_get_style_x(o,LV_PART_MAIN)!=x||lv_obj_get_style_y(o,LV_PART_MAIN)!=y)lv_obj_set_pos(o,x,y);
 if(lv_obj_get_style_width(o,LV_PART_MAIN)!=mx(1,w)||lv_obj_get_style_height(o,LV_PART_MAIN)!=mx(1,h))lv_obj_set_size(o,mx(1,w),mx(1,h));
 const bool hidden=w<=0||h<=0;
 if(hidden!=lv_obj_has_flag(o,LV_OBJ_FLAG_HIDDEN)){
  if(hidden)lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);else lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);
 }
#else
 place(o,x,y,w,h);
#endif
}
void browserHide(lv_obj_t* o){if(!lv_obj_has_flag(o,LV_OBJ_FLAG_HIDDEN))lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);}
void browserText(const tactula_native_api* a,lv_obj_t* l,const char* value,int size,uint32_t rgb){
#if TACTULA_MUSIC_SCROLL_SDK
 const auto* f=(const lv_font_t*)a->theme_font(size);
 if(f&&lv_obj_get_style_text_font(l,LV_PART_MAIN)!=f)lv_obj_set_style_text_font(l,f,0);
 const auto colour=lv_color_hex(rgb),old=lv_obj_get_style_text_color(l,LV_PART_MAIN);
 if(memcmp(&colour,&old,sizeof(colour)))lv_obj_set_style_text_color(l,colour,0);
 if(strcmp(lv_label_get_text(l),value))lv_label_set_text(l,value);
#else
 text(a,l,value,size,rgb);
#endif
}
void browserTextAlign(lv_obj_t* o,lv_text_align_t alignment){
#if TACTULA_MUSIC_SCROLL_SDK
 if(lv_obj_get_style_text_align(o,LV_PART_MAIN)==alignment)return;
#endif
 lv_obj_set_style_text_align(o,alignment,0);
}

// One bounded browser session. All objects and exact row IDs are owned by
// the host surface. Never retain LVGL pointers or start work during rendering.
constexpr uint32_t requestOp=TACTULA_X_HA_MUSIC_REQUEST,rowOp=TACTULA_X_HA_MUSIC_ROW,playerOp=TACTULA_X_HA_MUSIC_PLAYER;
constexpr unsigned categories=6,rows=12,buttons=49,rootButtons=41;
const char* kinds[]={"playlist","album","artist","track","radio","queue","search","browse_album","browse_artist"};
const char* titles[]={"Playlists","Albums","Artists","Tracks","Radio","Queue","Search results","Album tracks","Artist albums"};
constexpr unsigned albumView=7,artistView=8;
struct BrowseLocation {
 unsigned kind=0,filter=0,offset=0,window=0;
 bool favorites=false,recent=false;
 char query[65]{},uri[129]{},name[129]{};
};
struct Browser {
 char owner[64]{},query[65]{},draft[65]{};
 unsigned filter=0,kind=0,offset=0,count=0,enqueue=0,window=0;
 bool favorites=false,recent=false,requested=false,canBrowse=false;
 unsigned depth=0;
 char parentUri[129]{},parentName[129]{};
 BrowseLocation trail[2]{};
 int requestState=1;
 uint32_t lastPlay=0;
};
Browser browser;
// UI-only state belongs to each host-owned surface, not the shared cache.
// Destroying a popup drops its keyboard, picker and category-menu state.
struct BrowserUi {
 lv_obj_t* marker;
 bool keyboard=false,picker=false,menu=false;
 unsigned pickerOffset=0,capacity=0,start=0,count=0;
 uint32_t version=0;
 explicit BrowserUi(lv_obj_t* root):marker(lv_obj_get_child(root,rootButtons+2)){
  const char* v=lv_label_get_text(marker);
  if(strlen(v)>=8&&v[3]>='A'&&v[3]<='P'&&v[4]>='A'&&v[4]<='M'&&v[5]>='A'&&v[5]<='M'&&v[6]>='A'&&v[6]<='M'){
   keyboard=v[0]=='1';picker=v[1]=='1';menu=v[2]=='1';
   pickerOffset=v[3]-'A';capacity=v[4]-'A';start=v[5]-'A';count=v[6]-'A';
   for(const char* p=v+7;*p>='0'&&*p<='9';++p)version=version*10+unsigned(*p-'0');
  }
 }
 ~BrowserUi(){
  char v[24];snprintf(v,sizeof(v),"%c%c%c%c%c%c%c%lu",keyboard?'1':'0',picker?'1':'0',menu?'1':'0',
   int('A'+pickerOffset),int('A'+capacity),int('A'+start),int('A'+count),(unsigned long)version);
  if(strcmp(lv_label_get_text(marker),v))lv_label_set_text(marker,v);
 }
};
unsigned cachedOffset=0,cachedWindow=0;char cachedQuery[65]{};
uint32_t pageSerial=1;
void invalidateRows(){++pageSerial;if(!pageSerial)++pageSerial;}
bool owns(const char* id){return selected(id)&&!strcmp(browser.owner,id);}
void resetOwner(const char* id){
 if(owns(id))return;
 cachedOffset=cachedWindow=0;cachedQuery[0]=0;browser=Browser{};put(browser.owner,sizeof(browser.owner),id);invalidateRows();
}
lv_obj_t* listView(lv_obj_t* root){return lv_obj_get_child(root,3);}
bool isResult(unsigned i){return (i>=10&&i<14)||(i>=21&&i<29);}
unsigned resultIndex(unsigned i){return i<14?i-10:i-17;}
unsigned resultButton(unsigned i){return i<4?10+i:17+i;}
lv_obj_t* browserButton(lv_obj_t* root,unsigned i){
 if(isResult(i))return lv_obj_get_child(listView(root),resultIndex(i));
 return lv_obj_get_child(root,i<10?i+4:i<21?i:i-8);
}
bool playerInfo(const tactula_native_api* a,const char* id,char* name,size_t cap,bool& available){
 auto& x=*a->exchange;
 put(x.entity,sizeof(x.entity),id);
 if(a->exchange_call(playerOp))return false;
 put(name,cap,x.title[0]?x.title:id);
 available=strcmp(x.value,"unavailable")&&strcmp(x.value,"unknown")&&x.value[0];
 return true;
}
bool browserPlayer(const tactula_native_api* a,lv_obj_t* root,char* id,size_t cap){
 auto& x=*a->exchange;
 // The host binds a popup to the source Player tile, with no local output
 // override. A standalone library keeps its own configured-player picker.
 if(!a->exchange_call(TACTULA_X_DETAIL_CONTEXT)){
  if(!selected(x.selection))return false;
  put(id,cap,x.selection);return true;
 }
 const char* overrideId=lv_label_get_text(lv_obj_get_child(root,2));
 if(selected(overrideId)){
  char name[49];bool available=false;
  if(playerInfo(a,overrideId,name,sizeof(name),available)){put(id,cap,overrideId);return true;}
 }
 if(selected(x.selection)){put(id,cap,x.selection);return true;}
 return field(a,"default_player",id,cap)&&selected(id);
}
bool inCollection(){return browser.kind==albumView||browser.kind==artistView;}
unsigned collectionKind(const char* uri){
 const char* prefix=!strncmp(uri,"library://album/",16)?"library://album/":!strncmp(uri,"library://artist/",17)?"library://artist/":nullptr;
 if(!prefix)return 0;
 const char* p=uri+strlen(prefix);if(!*p)return 0;
 for(;*p;++p)if(*p<'0'||*p>'9')return 0;
 return !strcmp(prefix,"library://album/")?albumView:artistView;
}
const char* rowMediaType(const char* group){
 if(browser.kind==albumView)return "track";
 if(browser.kind==artistView)return "album";
 if(browser.kind!=6)return kinds[browser.kind];
 return !strncmp(group,"artists",7)?"artist":!strncmp(group,"albums",6)?"album":!strncmp(group,"tracks",6)?"track":!strncmp(group,"playlists",9)?"playlist":"radio";
}
void leaveCollections(){browser.depth=0;browser.parentUri[0]=browser.parentName[0]=0;}
void pushCollection(const char* uri,const char* name,unsigned kind){
 auto& old=browser.trail[browser.depth++];
 old.kind=browser.kind;old.filter=browser.filter;old.offset=browser.offset;old.window=browser.window;old.favorites=browser.favorites;old.recent=browser.recent;
 put(old.query,sizeof(old.query),browser.query);put(old.uri,sizeof(old.uri),browser.parentUri);put(old.name,sizeof(old.name),browser.parentName);
 browser.kind=kind;browser.offset=browser.window=0;browser.query[0]=0;browser.favorites=browser.recent=false;
 put(browser.parentUri,sizeof(browser.parentUri),uri);put(browser.parentName,sizeof(browser.parentName),name);
}
void popCollection(){
 if(!browser.depth)return;
 const auto& old=browser.trail[--browser.depth];
 browser.kind=old.kind;browser.filter=old.filter;browser.offset=old.offset;browser.window=old.window;browser.favorites=old.favorites;browser.recent=old.recent;
 put(browser.query,sizeof(browser.query),old.query);put(browser.parentUri,sizeof(browser.parentUri),old.uri);put(browser.parentName,sizeof(browser.parentName),old.name);
}
void playBrowserItem(const tactula_native_api* a,const char* id,const char* uri,const char* mediaType){
 if(!validUri(uri)||(browser.lastPlay&&millis()-browser.lastPlay<2000))return;
 char name[49];bool available=false;
 if(!playerInfo(a,id,name,sizeof(name),available)||!available)return;
 const char* mode=browser.enqueue==1?"add":browser.enqueue==2?"next":"play";
 char json[129];int len=snprintf(json,sizeof(json),"{\"media_id\":\"%s\",\"media_type\":\"%s\",\"enqueue\":\"%s\"}",uri,mediaType,mode);
 if(len<=0||size_t(len)>=sizeof(json))return;
 auto& x=*a->exchange;put(x.entity,sizeof(x.entity),id);put(x.module,sizeof(x.module),"music_assistant");
 put(x.widget,sizeof(x.widget),"play_media");put(x.value,sizeof(x.value),json);
 if(!a->exchange_call(TACTULA_X_HA_SERVICE))browser.lastPlay=millis();
}
void request(const tactula_native_api* a,const char* id){
 auto& x=*a->exchange;
 if(!selected(id))return;
 if(browser.kind==6){cachedOffset=browser.offset;cachedWindow=browser.window;}
 put(x.entity,sizeof(x.entity),id);const char* filters[]={"search","search_artist","search_album","search_track","search_playlist","search_radio"};
 put(x.widget,sizeof(x.widget),browser.kind==6?filters[browser.filter]:kinds[browser.kind]);
 put(x.value,sizeof(x.value),inCollection()?browser.parentUri:browser.kind==5?"":browser.query);
 x.width=browser.offset;x.has_progress=browser.favorites&&browser.kind!=5;x.progress=browser.recent&&browser.kind!=5?1:0;
 browser.requestState=a->exchange_call(inCollection()?TACTULA_X_HA_MUSIC_BROWSE:requestOp);browser.requested=browser.requestState==0;browser.count=0;invalidateRows();
}
// Only the host can fetch a thumbnail, based on the exact returned page row.
// Local markers live with the LVGL objects, so reopening a modal is safe.
void clearThumb(const tactula_native_api* a,lv_obj_t* b){
 auto* image=lv_obj_get_child(b,4);auto* marker=lv_obj_get_child(b,5);auto* fallback=lv_obj_get_child(b,6);
 const char* old=lv_label_get_text(marker);
 if(old[0]){
  if(a->image_set_rgb565)a->image_set_rgb565(image,nullptr,0,0);
  lv_label_set_text(marker,"");
 }
 browserHide(image);browserHide(fallback);
}
void rowThumb(const tactula_native_api* a,lv_obj_t* b,const char* id,unsigned i,const char* uri,int32_t token,const tactula_native_theme& t,int rh){
 auto* image=lv_obj_get_child(b,4);auto* marker=lv_obj_get_child(b,5);auto* fallback=lv_obj_get_child(b,6);
 char key[32];snprintf(key,sizeof(key),"%lu:%ld:",(unsigned long)pageSerial,(long)token);
 const char* old=lv_label_get_text(marker);const size_t n=strlen(key);
 if(strncmp(old,key,n)){clearThumb(a,b);lv_label_set_text(marker,key);}
 old=lv_label_get_text(marker);char state=old[n];
 if(!state&&token>0&&uri[0]){
  auto& x=*a->exchange;char exact[129];put(exact,sizeof(exact),uri);put(x.entity,sizeof(x.entity),id);put(x.value,sizeof(x.value),exact);
  x.selection_index=i;x.width=browser.offset;x.progress=token;
  int rc=a->exchange_call(TACTULA_X_HA_MUSIC_THUMBNAIL);
  if(rc){state=rc==1?'R':'F';char marked[35];snprintf(marked,sizeof(marked),"%s%c",key,state);lv_label_set_text(marker,marked);}
 }
 if(state=='R'){browserPlace(image,5,(rh-40)/2,40,40);browserHide(fallback); }
 else{
  browserHide(image);
  if(strcmp(lv_label_get_text(fallback),LV_SYMBOL_AUDIO))lv_label_set_text(fallback,LV_SYMBOL_AUDIO);
#if TACTULA_MUSIC_SCROLL_SDK
  const auto muted=lv_color_hex(t.muted),oldMuted=lv_obj_get_style_text_color(fallback,LV_PART_MAIN);
  if(memcmp(&muted,&oldMuted,sizeof(muted)))lv_obj_set_style_text_color(fallback,muted,0);
#else
  lv_obj_set_style_text_color(fallback,lv_color_hex(t.muted),0);
#endif
  browserTextAlign(fallback,LV_TEXT_ALIGN_CENTER);
  browserPlace(fallback,5,(rh-20)/2,40,20);
 }
}
unsigned rowsThatFit(int height,int rowHeight,int gap){
 if(height<rowHeight)return 0;
 return unsigned(mn(rows,(height+gap)/(rowHeight+gap)));
}
void browserRender(const tactula_native_api* a){
 auto* root=(lv_obj_t*)a->render_parent;if(!root)return;
 if(a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT){
  for(unsigned i=0;i<3;++i){auto* l=lv_label_create(root);lv_label_set_long_mode(l,LV_LABEL_LONG_MODE_DOTS);if(i==2)lv_obj_add_flag(l,LV_OBJ_FLAG_HIDDEN);}
  // Results are a fixed page; never create a scrollable or clipped list.
  auto* list=lv_obj_create(root);lv_obj_remove_style_all(list);
  lv_obj_remove_flag(list,LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(list,LV_OBJ_FLAG_CLICKABLE);
  for(unsigned i=0;i<buttons;++i){
   const bool row=isResult(i);
   auto* b=lv_obj_create(row?list:root);lv_obj_remove_style_all(b);lv_obj_remove_flag(b,LV_OBJ_FLAG_SCROLLABLE);lv_obj_add_flag(b,LV_OBJ_FLAG_CLICKABLE);
   if(row){lv_obj_remove_flag(b,LV_OBJ_FLAG_SCROLL_CHAIN_VER);lv_obj_remove_flag(b,LV_OBJ_FLAG_SCROLL_CHAIN_HOR);}
   auto* l=lv_label_create(b);lv_label_set_long_mode(l,LV_LABEL_LONG_MODE_DOTS);lv_obj_remove_flag(l,LV_OBJ_FLAG_CLICKABLE);
   if(row){
    auto* detail=lv_label_create(b);lv_label_set_long_mode(detail,LV_LABEL_LONG_MODE_DOTS);lv_obj_remove_flag(detail,LV_OBJ_FLAG_CLICKABLE);
    for(unsigned k=0;k<2;++k){auto* hidden=lv_label_create(b);lv_obj_add_flag(hidden,LV_OBJ_FLAG_HIDDEN);lv_obj_remove_flag(hidden,LV_OBJ_FLAG_CLICKABLE);}
    auto* image=lv_image_create(b);lv_obj_add_flag(image,LV_OBJ_FLAG_HIDDEN);lv_obj_remove_flag(image,LV_OBJ_FLAG_CLICKABLE);
    auto* artMarker=lv_label_create(b);lv_obj_add_flag(artMarker,LV_OBJ_FLAG_HIDDEN);
    auto* fallback=lv_label_create(b);lv_obj_add_flag(fallback,LV_OBJ_FLAG_HIDDEN);lv_obj_remove_flag(fallback,LV_OBJ_FLAG_CLICKABLE);
   }
   a->bind_click(b,100+i);
  }
  auto* input=lv_textarea_create(root);lv_textarea_set_one_line(input,true);lv_textarea_set_max_length(input,64);lv_textarea_set_placeholder_text(input,"Type to search");
  auto* keyboard=lv_keyboard_create(root);lv_keyboard_set_mode(keyboard,LV_KEYBOARD_MODE_TEXT_LOWER);lv_keyboard_set_textarea(keyboard,input);
  a->bind_click(keyboard,118);a->bind_click(input,118);
  lv_obj_add_flag(input,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(keyboard,LV_OBJ_FLAG_HIDDEN);
  auto* ui=lv_label_create(root);lv_label_set_text(ui,"");lv_obj_add_flag(ui,LV_OBJ_FLAG_HIDDEN);
 }
 if(lv_obj_get_child_count(root)!=rootButtons+3||lv_obj_get_child_count(listView(root))!=rows){a->exchange_call(TACTULA_X_RENDER_DONE);return;}
 tactula_native_theme t{};t.size=sizeof(t);if(a->theme_get(&t)){a->exchange_call(TACTULA_X_RENDER_DONE);return;}
 BrowserUi ui(root);
 ui.capacity=ui.start=ui.count=0;ui.version=pageSerial;
 const bool detail=a->exchange_call(TACTULA_X_DETAIL_CONTEXT)==0;
 auto& x=*a->exchange;char id[64]{},name[49]{};
 const bool ready=browserPlayer(a,root,id,sizeof(id)),own=owns(id);
 bool available=false;if(ready)playerInfo(a,id,name,sizeof(name),available);
 bool thumbs=false;
 if(ready&&own){
  put(x.entity,sizeof(x.entity),id);browser.canBrowse=a->exchange_call(TACTULA_X_HA_MUSIC_BROWSE)==0;
  x.selection_index=UINT32_MAX;thumbs=a->image_set_rgb565&&a->exchange_call(TACTULA_X_HA_MUSIC_THUMBNAIL)==0;
 }
 const int w=a->render_width,h=a->render_height,m=w>=650?12:6,W=mx(1,w-2*m),H=mx(1,h-2*m),gap=w>=650?8:4,px=W>=600?20:14;
 const bool wide=W>=500&&H>=340;
 const int bh=wide?42:32,side=wide?mn(200,W/4):0;
 const uint32_t accent=a->theme_colour(0x48A5FF);
 bool shown[buttons]{};
 auto* input=lv_obj_get_child(root,rootButtons);auto* keyboard=lv_obj_get_child(root,rootButtons+1);
 if(!(own&&ui.keyboard&&!ui.picker&&W>=210&&H>=210)){lv_obj_add_flag(input,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(keyboard,LV_OBJ_FLAG_HIDDEN);}
 auto button=[&](unsigned i,const char* label,int X,int Y,int width,int height,bool enabled,bool active=false,const char* detail="",const char* uri="",bool art=false){
  auto* b=browserButton(root,i);auto* l=lv_obj_get_child(b,0);
  shown[i]=width>0&&height>0;
  browserPlace(b,X,Y,width,height);
  const bool row=isResult(i),nav=i<categories;
  // Non-playable rows carry an empty URI and cannot trigger playback.
  if(enabled)lv_obj_remove_state(b,LV_STATE_DISABLED);else lv_obj_add_state(b,LV_STATE_DISABLED);
  lv_obj_set_style_radius(b,7,0);lv_obj_set_style_bg_color(b,lv_color_hex(active?accent:row?t.panel:nav?t.chip:t.button),0);
  lv_obj_set_style_bg_opa(b,enabled?LV_OPA_COVER:LV_OPA_50,0);
  lv_obj_set_style_bg_color(b,lv_color_hex(t.track),LV_STATE_PRESSED);
  browserText(a,l,label,px,enabled?(active?t.text_on:t.text):t.muted);
  browserTextAlign(l,row||nav?LV_TEXT_ALIGN_LEFT:LV_TEXT_ALIGN_CENTER);
  const int inset=row&&art?53:row||nav?10:4,lh=px+5;
  const bool two=row&&detail[0];
  browserPlace(l,inset,mx(0,(height-lh-(two?19:0))/2),width-inset-(row?10:inset),lh);
  if(row){
   auto* sub=lv_obj_get_child(b,1);browserText(a,sub,detail,14,t.muted);browserPlace(sub,inset,mx(0,(height-lh-19)/2)+lh,width-inset-10,two?19:0);
   if(!art)clearThumb(a,b);
   auto* u=lv_obj_get_child(b,2);auto* token=lv_obj_get_child(b,3);char serial[16];snprintf(serial,sizeof(serial),"%lu",(unsigned long)pageSerial);
   if(strcmp(lv_label_get_text(u),uri))lv_label_set_text(u,uri);
   if(strcmp(lv_label_get_text(token),serial))lv_label_set_text(token,serial);
  }
 };
 auto* title=lv_obj_get_child(root,0);auto* info=lv_obj_get_child(root,1);auto* list=listView(root);
 char status[129]={},heading[49]={};
 put(heading,sizeof(heading),ui.picker?"Choose player":own&&ui.keyboard?"Search library":own?(inCollection()?browser.parentName:titles[browser.kind]):"Music library");
 const int top=m+bh+gap,infoH=19,content=top+infoH+gap,bottom=m+H-bh;
 // The native modal's close control occupies the top-right corner.
 const int headerW=mx(1,W-(detail?64:0));
 const int playerW=wide?mn(300,headerW/2):headerW/2;
 browserText(a,title,heading,px,t.title);browserPlace(title,m,m+(bh-px-5)/2,headerW-playerW-gap,bh);
 if(W<210||H<210){
  browserText(a,info,"Enlarge Music library widget",14,t.muted);browserPlace(info,m,top,W,infoH);browserPlace(list,0,0,0,0);
 }else{
  char playerLabel[64];snprintf(playerLabel,sizeof(playerLabel),"%s%s",ready?(name[0]?name:id):"Choose player",detail?"":"  v");
  button(17,playerLabel,m+headerW-playerW,m,playerW,bh,!detail,ui.picker);
  if(!ready)put(status,sizeof(status),"Choose a configured Music Assistant player");
  else if(!own)put(status,sizeof(status),"Choose a category to browse");
  else if(browser.requestState==-3)put(status,sizeof(status),"Low memory - retry later");
  else if(browser.requestState==-2)put(status,sizeof(status),"Previous request busy - refresh");
  else if(browser.requestState==-4)put(status,sizeof(status),"Library widget context refused");
  else if(browser.requestState==-5)put(status,sizeof(status),"Player selection refused");
  else if(browser.requestState==-6)put(status,sizeof(status),"Home Assistant disconnected");
  else if(browser.requestState==-1)put(status,sizeof(status),"Request refused - refresh");
  else if(!browser.requested)put(status,sizeof(status),"Choose a category or refresh");
  else put(status,sizeof(status),"Loading library...");
  if(own&&ui.keyboard&&!ui.picker){
   snprintf(status,sizeof(status),"Search %s",titles[browser.kind]);
   const int inputH=wide?48:34;
   browserPlace(input,m,content,W,inputH);
   lv_obj_set_style_bg_color(input,lv_color_hex(t.panel),0);
   lv_obj_set_style_bg_opa(input,LV_OPA_COVER,0);
   lv_obj_set_style_text_color(input,lv_color_hex(t.text),0);
   const auto* font=(const lv_font_t*)a->theme_font(px);if(font)lv_obj_set_style_text_font(input,font,0);
   const int ky=content+inputH+gap;
   lv_obj_align(keyboard,LV_ALIGN_TOP_LEFT,m,ky);
   browserPlace(keyboard,m,ky,W,bottom-ky-gap);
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
   button(47,"Clear",m,bottom,(W-2*gap)/3,bh,true);
   button(18,"Search",m+(W+gap)/3,bottom,(W-2*gap)/3,bh,true,true);
   button(19,"Cancel",m+headerW-playerW,m,playerW,bh,true);shown[17]=false;
   browserPlace(list,0,0,0,0);
  }else if(ui.picker){
   const int rh=wide?58:46,navW=(W-2*gap)/3,viewH=bottom-content-gap;
   const unsigned capacity=rowsThatFit(viewH,rh,gap);
   ui.capacity=capacity;
   if(capacity)ui.pickerOffset=(ui.pickerOffset/capacity)*capacity;
   unsigned count=0;
   for(unsigned i=0;i<capacity&&ui.pickerOffset+i<16;++i){
    x.entity[0]=0;x.selection_index=ui.pickerOffset+i;
    if(a->exchange_call(playerOp))break;
    char candidate[64];put(candidate,sizeof(candidate),x.entity);
    button(resultButton(i),x.title[0]?x.title:candidate,0,i*(rh+gap),W-gap,rh,true,!strcmp(candidate,id),x.value,candidate);++count;
   }
   put(status,sizeof(status),!capacity?"Enlarge Music library widget":count?"Select an output for this library":"Set players in the device web interface");
   browserPlace(list,m,content,W,viewH);
   ui.count=count;
   button(14,"Previous",m,bottom,navW,bh,capacity&&ui.pickerOffset>0);
   button(19,"Cancel",m+navW+gap,bottom,navW,bh,true);
   bool more=false;
   if(capacity&&count==capacity&&ui.pickerOffset+capacity<16){x.entity[0]=0;x.selection_index=ui.pickerOffset+capacity;more=!a->exchange_call(playerOp);}
   button(16,"Next",m+2*(navW+gap),bottom,navW,bh,more);
  }else if(!wide&&ui.menu){
   put(status,sizeof(status),"Choose a library category");
   const int bw=(W-gap)/2,rh=mn(48,(m+H-content-3*gap)/4);
   for(unsigned i=0;i<categories;++i)button(i,titles[i],m+(i%2)*(bw+gap),content+(i/2)*(rh+gap),bw,rh,ready,own&&browser.kind==i);
   button(48,"Back",m,content+3*(rh+gap),W/2-gap,rh,true);if(own&&cachedQuery[0])button(20,"Results",m+W/2,content+3*(rh+gap),W/2,rh,true);
   browserPlace(list,0,0,0,0);
  }else{
   const int X=m+(wide?side+gap:0),CW=W-(X-m);
   if(wide){
    const int navH=mn(46,(bottom-content-6*gap)/7);
    for(unsigned i=0;i<categories;++i)button(i,titles[i],m,content+i*(navH+gap),side,navH,ready,own&&browser.kind==i);
    if(own&&cachedQuery[0])button(20,"Search results",m,content+6*(navH+gap),side,navH,ready,browser.kind==6);
   }
   int y=content;
   if(!wide){button(48,"Browse categories",X,y,CW,bh,true);y+=bh+gap;}
   const int fw=(CW-3*gap)/4;
   const bool library=ready&&(!own||browser.kind!=5);
   const char* modes[]={"Play now","Add to queue","Play next"};
   const char* collectionModes[]={"Play","Add","Next"};
   if(own&&inCollection()){
    button(35,"Back",X,y,fw,bh,true);
    char entire[32];snprintf(entire,sizeof(entire),"%s %s",collectionModes[browser.enqueue],browser.kind==albumView?"album":"artist");
    button(36,entire,X+fw+gap,y,2*fw+gap,bh,available);
   }else{
    button(6,own&&browser.kind==6?browser.query:"Search",X,y,own&&browser.kind==6?CW-fw-gap:fw,bh,ready,own&&browser.query[0]);
    if(!(own&&browser.kind==6))button(7,wide?"Favourites":"Faves",X+fw+gap,y,fw,bh,library,own&&browser.favorites);
    if(!(own&&browser.kind==6))button(8,"Recent",X+2*(fw+gap),y,fw,bh,library,own&&browser.recent);
   }
   button(9,own?modes[browser.enqueue]:"Play",X+3*(fw+gap),y,fw,bh,library);
   y+=bh+gap;
   if(own&&browser.kind==6){
    const char* labels[]={"All","Artists","Albums","Tracks","Playlists","Radio"};
    const int cols=wide?6:3,tw=(CW-(cols-1)*gap)/cols;
    for(unsigned j=0;j<6;++j)button(29+j,labels[j],X+(j%cols)*(tw+gap),y+(j/cols)*(bh+gap),tw,bh,ready,browser.filter==j);
    y+=(6/cols)*(bh+gap);
   }
   const int rh=wide?48:44,viewH=bottom-y-gap;
   const unsigned capacity=rowsThatFit(viewH,rh,gap);
   ui.capacity=capacity;
   browserPlace(list,X,y,CW,viewH);
   unsigned count=0,visibleCount=0,start=0;
   if(!capacity)put(status,sizeof(status),"Enlarge Music library widget");
   if(capacity&&own&&browser.requested&&ready){
    // Probe the host-owned batch for its count, then render just one
    // screenful. Child indices remain the original batch row indices so
    // exact URI validation and artwork attachment still use the same row.
    put(x.entity,sizeof(x.entity),id);x.selection_index=0;
    const int probe=a->exchange_call(rowOp);
    if(probe==1&&x.width==browser.offset&&x.height>0&&x.height<=rows){
     count=x.height;
     start=(browser.window/capacity)*capacity;
     if(start>=count)start=((count-1)/capacity)*capacity;
    }
    for(unsigned i=start;i<start+capacity&&i<rows;++i){
     if(count&&i>=count)break;
     put(x.entity,sizeof(x.entity),id);x.selection_index=i;
     const int rc=i==0?probe:a->exchange_call(rowOp);
     if(rc==0){put(status,sizeof(status),"Loading library...");break;}
     if(rc==-4||rc==-5||rc==-6){put(status,sizeof(status),"Library unavailable - refresh");break;}
     if(rc==-1){put(status,sizeof(status),inCollection()?"Collection unavailable or too large - refresh":"Library request failed - refresh");break;}
     if(rc==-2){if(!i)put(status,sizeof(status),"No items found");break;}
     if(rc!=1||x.width!=browser.offset||!count){put(status,sizeof(status),"Results changed - refresh");break;}
     ++visibleCount;
     const char* type=rowMediaType(x.secondary_title);
     const unsigned collection=collectionKind(x.value);
     const bool expandable=browser.canBrowse&&browser.depth<2&&browser.kind!=5&&x.secondary[0]&&strcmp(x.secondary,"Unnamed item")&&
       ((collection==albumView&&!strcmp(type,"album"))||(collection==artistView&&!strcmp(type,"artist")));
     char payloadJson[129],subtitle[65];
     const bool playable=available&&browser.kind!=5&&x.secondary[0]&&strcmp(x.secondary,"Unnamed item")&&payload(x.value,payloadJson,sizeof(payloadJson))&&strlen(x.value)+strlen(type)+53<129;
     if(expandable)snprintf(subtitle,sizeof(subtitle),"%s%sOpen %s >",x.secondary_title,x.secondary_title[0]?" | ":"",collection==albumView?"album":"artist");
     else put(subtitle,sizeof(subtitle),x.secondary_title);
     const bool art=thumbs&&CW>=145;
     const unsigned b=resultButton(i);
     button(b,x.secondary[0]?x.secondary:"Unnamed item",0,(i-start)*(rh+gap),CW-gap,rh,expandable||playable||(browser.kind==5&&!strncmp(x.secondary_title,"Now playing",11)),browser.kind==5&&!strncmp(x.secondary_title,"Now playing",11),subtitle,expandable||playable?x.value:"",art);
     if(art)rowThumb(a,browserButton(root,b),id,i,x.value,x.progress,t,rh);
     snprintf(status,sizeof(status),"%s  %u-%u%s",titles[browser.kind],browser.offset+start+1,browser.offset+start+visibleCount,available?"":"  / Player unavailable");
    }
   }
   if(own&&capacity)browser.count=count;
   ui.start=start;ui.count=visibleCount;
   const int navW=(CW-2*gap)/3;
   button(14,"Previous",X,bottom,navW,bh,own&&ready&&capacity&&(browser.offset>=rows||start>0));
   button(15,"Refresh",X+navW+gap,bottom,navW,bh,ready);
   button(16,"Next page",X+2*(navW+gap),bottom,navW,bh,own&&ready&&capacity&&visibleCount==mn(capacity,count-start)&&visibleCount>0&&(start+visibleCount<count||(count==rows&&browser.offset<=1000000-rows)));
   if(own&&browser.lastPlay&&millis()-browser.lastPlay<2000)put(status,sizeof(status),"Playback request sent");
  }
  if(own&&!ui.keyboard&&!ui.picker&&browser.query[0]){char filtered[129];snprintf(filtered,sizeof(filtered),"%.53s | Search: %.64s",status,browser.query);put(status,sizeof(status),filtered);}
  browserText(a,info,status,14,t.muted);browserPlace(info,m,top,W,infoH);
 }
 for(unsigned i=0;i<buttons;++i)if(!shown[i]){auto* b=browserButton(root,i);browserHide(b);if(isResult(i))clearThumb(a,b);}
 a->exchange_call(TACTULA_X_RENDER_DONE);
}
void browserAction(const tactula_native_api* a){
 const unsigned i=a->action_id>=100?a->action_id-100:999;
 if(i>=buttons)return;
 auto* root=(lv_obj_t*)a->render_parent;if(!root||lv_obj_get_child_count(root)!=rootButtons+3)return;
 auto* b=browserButton(root,i);if(lv_obj_has_flag(b,LV_OBJ_FLAG_HIDDEN))return;
 BrowserUi ui(root);
 const bool detail=a->exchange_call(TACTULA_X_DETAIL_CONTEXT)==0;
 auto& x=*a->exchange;char id[64]{};
 const bool ready=browserPlayer(a,root,id,sizeof(id));
 if(i==17&&detail)return;
 if(i==17){ui.picker=!ui.picker;ui.pickerOffset=0;ui.keyboard=false;ui.menu=false;invalidateRows();return;}
 if(ui.picker){
  if(i==19){ui.picker=false;invalidateRows();return;}
  if(i==14&&ui.version==pageSerial&&ui.capacity&&ui.pickerOffset){ui.pickerOffset=ui.pickerOffset>=ui.capacity?ui.pickerOffset-ui.capacity:0;invalidateRows();return;}
  if(i==16&&ui.version==pageSerial&&ui.capacity&&ui.count==ui.capacity&&ui.pickerOffset+ui.capacity<16){x.entity[0]=0;x.selection_index=ui.pickerOffset+ui.capacity;if(!a->exchange_call(playerOp)){ui.pickerOffset+=ui.capacity;invalidateRows();}return;}
  if(isResult(i)){
   char serial[16];snprintf(serial,sizeof(serial),"%lu",(unsigned long)pageSerial);
   if(strcmp(lv_label_get_text(lv_obj_get_child(b,3)),serial))return;
   char target[64],name[49];bool available=false;
   put(target,sizeof(target),lv_label_get_text(lv_obj_get_child(b,2)));
   if(!selected(target)||!playerInfo(a,target,name,sizeof(name),available))return;
   lv_label_set_text(lv_obj_get_child(root,2),target);
   resetOwner(target);ui.picker=false;ui.menu=false;ui.keyboard=false;invalidateRows();
   request(a,target);
  }
  return;
 }
 if(i==48){ui.menu=!ui.menu;invalidateRows();return;}
 if(!ready)return;
 if(isResult(i)&&!owns(id))return;
 resetOwner(id);
 if(i==20&&cachedQuery[0]){leaveCollections();browser.kind=6;ui.menu=false;browser.offset=cachedOffset;browser.window=cachedWindow;put(browser.query,sizeof(browser.query),cachedQuery);request(a,id);return;}
 if(i<categories){leaveCollections();browser.kind=i;browser.offset=browser.window=0;browser.query[0]=0;browser.favorites=browser.recent=false;ui.keyboard=ui.menu=false;request(a,id);return;}
 if(i==35&&inCollection()){popCollection();request(a,id);return;}
 if(i==36&&inCollection()){playBrowserItem(a,id,browser.parentUri,browser.kind==albumView?"album":"artist");return;}
 if(i==6&&!inCollection()){lv_textarea_set_text(lv_obj_get_child(root,rootButtons),browser.query);ui.keyboard=true;invalidateRows();return;}
 if(i>=29&&i<35&&browser.kind==6){if(browser.filter==i-29&&browser.requested)return;browser.filter=i-29;browser.offset=browser.window=0;request(a,id);return;}
 if(i==7&&browser.kind!=5&&!inCollection()){browser.favorites=!browser.favorites;browser.offset=browser.window=0;request(a,id);return;}
 if(i==8&&browser.kind!=5&&!inCollection()){browser.recent=!browser.recent;browser.offset=browser.window=0;request(a,id);return;}
 if(i==9){browser.enqueue=(browser.enqueue+1)%3;return;}
 if(isResult(i)&&browser.kind!=5&&!ui.keyboard&&!ui.menu&&browser.requested&&resultIndex(i)<browser.count){
  char serial[16];snprintf(serial,sizeof(serial),"%lu",(unsigned long)pageSerial);
  if(strcmp(lv_label_get_text(lv_obj_get_child(b,3)),serial))return;
  const char* uri=lv_label_get_text(lv_obj_get_child(b,2));
  if(!validUri(uri))return;
  const char* mediaType=rowMediaType(lv_label_get_text(lv_obj_get_child(b,1)));
  const unsigned kind=collectionKind(uri);
  if(browser.canBrowse&&browser.depth<2&&((kind==albumView&&!strcmp(mediaType,"album"))||(kind==artistView&&!strcmp(mediaType,"artist")))){
   pushCollection(uri,lv_label_get_text(lv_obj_get_child(b,0)),kind);request(a,id);return;
  }
  playBrowserItem(a,id,uri,mediaType);
  return;
 }
 if(i==14||i==16){
  if(ui.version!=pageSerial||!ui.capacity)return;
  if(i==14){
   if(ui.start){browser.window=ui.start>=ui.capacity?ui.start-ui.capacity:0;}
   else if(browser.offset>=rows){browser.offset-=rows;browser.window=rows-1;request(a,id);return;}
   else return;
  }else{
   if(!browser.requested||!ui.count||ui.start>=browser.count||ui.count!=unsigned(mn(ui.capacity,browser.count-ui.start)))return;
   if(ui.start+ui.count<browser.count)browser.window=ui.start+ui.capacity;
   else if(browser.count==rows&&browser.offset<=1000000-rows){browser.offset+=rows;browser.window=0;request(a,id);return;}
   else return;
  }
  if(browser.kind==6)cachedWindow=browser.window;
  invalidateRows();return;
 }
 if(i==15){request(a,id);return;}
 if(!ui.keyboard)return;
 if(i==18){const char* term=lv_textarea_get_text(lv_obj_get_child(root,rootButtons));if(!term[0])return;ui.keyboard=false;leaveCollections();browser.kind=6;browser.filter=0;browser.favorites=browser.recent=false;put(browser.query,sizeof(browser.query),term);put(cachedQuery,sizeof(cachedQuery),term);cachedOffset=cachedWindow=0;browser.offset=browser.window=0;request(a,id);return;}
 if(i==19){ui.keyboard=false;invalidateRows();return;}
 if(i==47)lv_textarea_set_text(lv_obj_get_child(root,rootButtons),"");
}
void registerBrowser(const tactula_native_api* a){
 auto& x=*a->exchange;
 put(x.module,sizeof(x.module),"music-assistant");put(x.widget,sizeof(x.widget),"library");
 put(x.title,sizeof(x.title),"Music library");put(x.icon,sizeof(x.icon),"mdi:music-box-multiple");
 x.width=4;x.height=3;x.has_progress=0;
 if(a->exchange_call(TACTULA_X_REGISTER)||a->exchange_call(TACTULA_X_RENDER_PERSISTENT))return;
 x.width=500;a->exchange_call(TACTULA_X_RENDER_INTERVAL);
}
#endif
int registerField(const tactula_native_api* a,const char* k,const char* label,const char* kind,const char* options=""){
 auto& x=*a->exchange;
 put(x.widget,sizeof(x.widget),k);put(x.title,sizeof(x.title),label);
 put(x.entity,sizeof(x.entity),kind);put(x.secondary,sizeof(x.secondary),options);
 x.value[0]=0;x.width=x.height=x.has_progress=0;
 return a->exchange_call(TACTULA_X_FIELD);
}
}
extern "C" void app_main(int argc,char** argv){
 if(argc!=1||!argv||!argv[0])return;
 const auto* a=(const tactula_native_api*)argv[0];
 if(a->abi!=TACTULA_NATIVE_ABI||a->size<sizeof(*a)||!a->exchange)return;
 auto& x=*a->exchange;
 if(a->event==TACTULA_NATIVE_START){
  put(x.entity,sizeof(x.entity),"media_player");put(x.title,sizeof(x.title),"Music Assistant players");x.width=16;
  if(a->exchange_call(TACTULA_X_SETTING_ENTITY))return;
  put(x.entity,sizeof(x.entity),"media");put(x.title,sizeof(x.title),"Music Assistant");
  if(a->exchange_call(TACTULA_X_MENU))return;
  put(x.widget,sizeof(x.widget),"presets");put(x.title,sizeof(x.title),"Music presets");
  put(x.value,sizeof(x.value),"Use Music Assistant player entities and explicit media URIs.");
  if(a->exchange_call(TACTULA_X_CARD)||registerField(a,"default_player","Default player","ha_entity","media_player"))return;
  put(x.widget,sizeof(x.widget),"default_player");x.entity[0]=0;
  if(a->exchange_call(TACTULA_X_ENTITY_POLICY))return;
  for(unsigned i=0;i<slots;++i){
   char k[24],label[49];key(k,sizeof(k),i,"name");snprintf(label,sizeof(label),"Preset %u name",i+1);
   if(registerField(a,k,label,"text"))return;
   key(k,sizeof(k),i,"uri");snprintf(label,sizeof(label),"Preset %u media URI",i+1);
   if(registerField(a,k,label,"text"))return;
  }
  put(x.module,sizeof(x.module),"music-assistant");put(x.widget,sizeof(x.widget),"presets");
  put(x.title,sizeof(x.title),"Music presets");put(x.icon,sizeof(x.icon),"mdi:music-circle");
  x.width=4;x.height=3;x.has_progress=0;
  if(a->exchange_call(TACTULA_X_REGISTER)||a->exchange_call(TACTULA_X_RENDER_PERSISTENT))return;
  x.width=1000;a->exchange_call(TACTULA_X_RENDER_INTERVAL);
  music_player_main(argc,argv);
#if TACTULA_MUSIC_LIBRARY_SDK
  registerBrowser(a);
#endif
 }else if(a->event==TACTULA_NATIVE_STOP){
  music_player_main(argc,argv);
#if TACTULA_MUSIC_LIBRARY_SDK
  browser=Browser{};
#endif
 }else if((a->event==TACTULA_NATIVE_RENDER||a->event==TACTULA_NATIVE_ACTION)&&!strcmp(x.widget,"player")){
  music_player_main(argc,argv);
 }
#if TACTULA_MUSIC_LIBRARY_SDK
 else if(a->event==TACTULA_NATIVE_RENDER&&!strcmp(x.widget,"library"))browserRender(a);
 else if(a->event==TACTULA_NATIVE_ACTION&&!strcmp(x.widget,"library"))browserAction(a);
#endif
 else if(a->event==TACTULA_NATIVE_RENDER)render(a);
 else if(a->event==TACTULA_NATIVE_ACTION){
  if(a->action_id<1||a->action_id>slots)return;
  char name[49],state[32],k[24],uri[129],json[129];
  if(!player(a,name,sizeof(name),state,sizeof(state)))return;
  key(k,sizeof(k),a->action_id-1,"uri");
  if(!field(a,k,uri,sizeof(uri))||!payload(uri,json,sizeof(json)))return;
  put(x.entity,sizeof(x.entity),x.selection);put(x.module,sizeof(x.module),"music_assistant");
  put(x.widget,sizeof(x.widget),"play_media");put(x.value,sizeof(x.value),json);
  a->exchange_call(TACTULA_X_HA_SERVICE);
 }
}

