// Native media player: initial transport/rendering slice, not yet v2 parity.
#include "tactula_module_sdk.h"
#include <Arduino.h>
#include <lvgl.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <esp_heap_caps.h>
namespace {
void put(char* d,size_t n,const char* s){strlcpy(d,s,n);}
struct State {char name[49]{},state[32]{},title[129]{},artist[129]{},album[129]{},repeat[49]{},source[129]{},app[129]{};
 float position=NAN,duration=NAN;int volume=-1,mute=-1,shuffle=-1,features=-1;bool available=false,tv=false,pending=false,configured=false;};
bool attr(const tactula_native_api* a,const char* key){
 auto& x=*a->exchange;put(x.entity,sizeof(x.entity),x.selection);put(x.widget,sizeof(x.widget),key);
 return a->exchange_call(TACTULA_X_HA_MEDIA_ATTRIBUTE)==0;
}
bool read(const tactula_native_api* a,State& s){
 auto& x=*a->exchange;if(strncmp(x.selection,"media_player.",13)||!x.selection[13])return false;
 s.configured=true;put(x.entity,sizeof(x.entity),x.selection);
 const int rc=a->exchange_call(TACTULA_X_HA_STATE);
 if(rc){s.pending=rc==1;return false;}
 put(s.name,sizeof(s.name),x.title);put(s.state,sizeof(s.state),x.value);
 if(attr(a,"title"))put(s.title,sizeof(s.title),x.value);
 if(attr(a,"artist"))put(s.artist,sizeof(s.artist),x.value);
 if(attr(a,"album"))put(s.album,sizeof(s.album),x.value);
 if(attr(a,"playback")){
  char* end=nullptr;s.position=strtof(x.secondary,&end);
  if(end&&*end==',')s.duration=strtof(end+1,nullptr);
  sscanf(x.value,"%d,%d,%d",&s.volume,&s.mute,&s.shuffle);
  s.features=x.progress;put(s.repeat,sizeof(s.repeat),x.title);
  if(!strcmp(s.state,"playing")&&isfinite(s.position))s.position+=x.height/1000.0f;
 }
 if(attr(a,"source"))put(s.source,sizeof(s.source),x.value);
 if(attr(a,"app"))put(s.app,sizeof(s.app),x.value);
 if(attr(a,"device_class"))s.tv=!strcmp(x.value,"tv");
 else if(attr(a,"webos"))s.tv=!strcmp(x.value,"1");
 return s.available=true;
}
bool supports(const State& s,int flag){return s.available&&(s.features<0||(s.features&flag));}
bool playing(const State& s){return !strcmp(s.state,"playing");}
// Generic "on" does not tell us whether an app is playing or paused.
// Use HA's toggle when both transport commands are supported.
bool togglePlayback(const State& s){return (!strcmp(s.state,"on")||!strcmp(s.state,"buffering"))&&supports(s,1)&&supports(s,16384);}
bool pauseControl(const State& s){return playing(s)||((!strcmp(s.state,"on")||!strcmp(s.state,"buffering"))&&!supports(s,16384)&&supports(s,1));}
const char* playbackIcon(const State& s){return togglePlayback(s)?"mdi:play-pause":pauseControl(s)?"mdi:pause":"mdi:play";}
const char* playbackFallback(const State& s){return togglePlayback(s)?">/II":pauseControl(s)?"II":">";}
int flag(const State& s,unsigned i){switch(i){case 0:return 16;case 1:return pauseControl(s)?1:16384;case 2:return 32;case 3:case 5:return 1024;case 4:return 4096;default:return 0;}}
const char* service(const State& s,unsigned i){switch(i){case 0:return "media_previous_track";case 1:return s.features<0||togglePlayback(s)?"media_play_pause":pauseControl(s)?"media_pause":"media_play";case 2:return "media_next_track";case 3:return "volume_down";case 4:return "media_stop";case 5:return "volume_up";default:return "";}}
const char* glyph(unsigned i,bool play){switch(i){case 0:return LV_SYMBOL_PREV;case 1:return play?LV_SYMBOL_PAUSE:LV_SYMBOL_PLAY;case 2:return LV_SYMBOL_NEXT;case 3:return LV_SYMBOL_MINUS;case 4:return LV_SYMBOL_STOP;default:return LV_SYMBOL_PLUS;}}
int mx(int a,int b){return a>b?a:b;}int mn(int a,int b){return a<b?a:b;}
int clampSize(int x,int lo,int hi){return mn(hi,mx(lo,x));}
int controlIcon(int size){return size>=72?56:size>=54?40:size>=38?28:size>=26?20:14;}
void pos(lv_obj_t* o,int x,int y,int w,int h){lv_obj_set_pos(o,x,y);lv_obj_set_size(o,mx(1,w),mx(1,h));}
void label(const tactula_native_api* a,lv_obj_t* o,const char* s,int px,uint32_t rgb){
 const auto* f=(const lv_font_t*)a->theme_font(px);if(f)lv_obj_set_style_text_font(o,f,0);
 lv_obj_set_style_text_color(o,lv_color_hex(rgb),0);
 if(strcmp(lv_label_get_text(o),s))lv_label_set_text(o,s);
}
void visible(lv_obj_t* o,bool yes){if(yes)lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);else lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);}
void icon(const tactula_native_api* a,lv_obj_t* o,const char* name,const char* fallback,int px,uint32_t rgb){
 uint32_t cp=0;const auto* f=(const lv_font_t*)a->theme_icon(name,px,&cp);
 char b[5]={};if(f&&cp&&cp<=0x10ffff){
 if(cp<128)b[0]=cp;else if(cp<2048){b[0]=0xc0|(cp>>6);b[1]=0x80|(cp&63);}
 else if(cp<65536){b[0]=0xe0|(cp>>12);b[1]=0x80|((cp>>6)&63);b[2]=0x80|(cp&63);}
 else{b[0]=0xf0|(cp>>18);b[1]=0x80|((cp>>12)&63);b[2]=0x80|((cp>>6)&63);b[3]=0x80|(cp&63);}
 lv_obj_set_style_text_font(o,f,0);
 // Persistent labels own their UTF-8 text. Avoid freeing/reallocating and
 // refreshing an unchanged glyph on every media-state/position refresh.
 const char* current=lv_label_get_text(o);
 if(!current||strcmp(current,b))lv_label_set_text(o,b);
 }else label(a,o,fallback,px,rgb);
 lv_obj_set_style_text_color(o,lv_color_hex(rgb),0);lv_obj_center(o);
}
constexpr unsigned ART=10,VOL=11,VOLTEXT=12,MUTE=13,TIME=14,ALBUM=15,SHUFFLE=16,REPEAT=17,SOURCE=18,POWER=19,SEEK=20;
constexpr unsigned SIDE=192;
// Single bounded image job and cache; no retained LVGL pointers.
struct ArtCache{char entity[64],picture[129],pendingEntity[64],pendingPicture[129];uint32_t attempted;bool busy,ready;uint16_t pixels[SIDE*SIDE];};
ArtCache* art=nullptr;
// Keep the shared decoded cover at SIDE pixels, but install a buffer matching
// the actual widget size. This avoids LVGL transformed RGB565 image drawing.
bool setCover(const tactula_native_api* a,lv_obj_t* img,int side){
 if(side<16||side>320)return false;
 if(side==SIDE)return a->image_set_rgb565(img,art->pixels,SIDE,SIDE)==0;
 auto* scaled=(uint16_t*)heap_caps_calloc(size_t(side)*side,sizeof(uint16_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
 if(!scaled)return false;
 // Bilinear interpolation of RGB565 channels, with pixel-centre sampling.
 // Interpolate each channel separately to avoid colour carry across bits.
 auto coord=[&](int p){return clampSize(((2*p+1)*int(SIDE)*128)/side-128,0,(SIDE-1)*256);};
 for(int y=0;y<side;++y){
  const int fy=coord(y),y0=fy>>8,y1=mn(y0+1,SIDE-1),wy=fy&255;
  for(int x=0;x<side;++x){
   const int fx=coord(x),x0=fx>>8,x1=mn(x0+1,SIDE-1),wx=fx&255;
   const uint16_t p=art->pixels[y0*SIDE+x0],q=art->pixels[y0*SIDE+x1],
                  r=art->pixels[y1*SIDE+x0],t=art->pixels[y1*SIDE+x1];
   const unsigned a=(256-wx)*(256-wy),b=wx*(256-wy),c=(256-wx)*wy,d=wx*wy;
   auto channel=[&](unsigned shift,unsigned mask){
    return ((((p>>shift)&mask)*a+((q>>shift)&mask)*b+((r>>shift)&mask)*c+((t>>shift)&mask)*d+32768)>>16)<<shift;
   };
   scaled[size_t(y)*side+x]=channel(11,31)|channel(5,63)|channel(0,31);
  }
 }
 const bool ok=a->image_set_rgb565(img,scaled,side,side)==0;
 heap_caps_free(scaled);return ok;
}
void artwork(const tactula_native_api* a,lv_obj_t* cover,int side,bool active){
 auto* img=lv_obj_get_child(cover,0);auto* fallback=lv_obj_get_child(cover,1);
 auto& x=*a->exchange;char picture[129]={};
 if(active&&(attr(a,"picture_key")||attr(a,"picture")))put(picture,sizeof(picture),x.value);
 if(art&&art->busy){int result=a->camera_poll(art->pixels,SIDE*SIDE);
  if(result!=0){art->busy=false;art->ready=result==1;put(art->entity,sizeof(art->entity),art->pendingEntity);put(art->picture,sizeof(art->picture),art->pendingPicture);}
 }
 bool same=art&&art->ready&&picture[0]&&!strcmp(art->entity,x.selection)&&!strcmp(art->picture,picture);
 // A label stores the identity of the image currently copied into this surface.
 auto* marker=lv_obj_get_child(cover,2);
 char key[208];snprintf(key,sizeof(key),"%s|%s|%d",x.selection,picture,side);
 if(same&&strcmp(lv_label_get_text(marker),key)){
  if(setCover(a,img,side))lv_label_set_text(marker,key);
 }
 bool shown=picture[0]&&!strcmp(lv_label_get_text(marker),key);
 if(!shown&&lv_label_get_text(marker)[0]){a->image_set_rgb565(img,nullptr,0,0);lv_label_set_text(marker,"");}
 visible(img,shown);visible(fallback,!shown);
 if(shown)lv_obj_center(img);
 if(art&&!art->busy&&!same&&picture[0]){
  const bool tried=!strcmp(art->pendingEntity,x.selection)&&!strcmp(art->pendingPicture,picture);
  if(!tried||!art->attempted||millis()-art->attempted>=30000){
   art->attempted=millis();put(art->pendingEntity,sizeof(art->pendingEntity),x.selection);put(art->pendingPicture,sizeof(art->pendingPicture),picture);
   put(x.entity,sizeof(x.entity),x.selection);x.width=x.height=SIDE;
   if(!a->exchange_call(TACTULA_X_HA_MEDIA_ARTWORK))art->busy=true;
  }
 }
}
void render(const tactula_native_api* a){
 auto* root=(lv_obj_t*)a->render_parent;if(!root)return;
 const bool detail=a->exchange_call(TACTULA_X_DETAIL_CONTEXT)==0;
 const bool create=a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT;
 if(create){
  for(unsigned i=0;i<3;++i){auto* l=lv_label_create(root);lv_label_set_long_mode(l,LV_LABEL_LONG_MODE_DOTS);}
  auto* bar=lv_bar_create(root);lv_bar_set_range(bar,0,1000);
  for(unsigned i=0;i<6;++i){auto* b=lv_obj_create(root);lv_obj_remove_style_all(b);lv_obj_remove_flag(b,LV_OBJ_FLAG_SCROLLABLE);lv_label_create(b);a->bind_click(b,1+i);}
  auto* cover=lv_obj_create(root);lv_obj_remove_style_all(cover);lv_obj_remove_flag(cover,LV_OBJ_FLAG_SCROLLABLE);lv_image_create(cover);lv_label_create(cover);visible(lv_label_create(cover),false);
  auto* slider=lv_slider_create(root);a->exchange->selection_index=0;a->exchange->width=VOL;a->exchange->height=1000;a->exchange_call(TACTULA_X_BIND_ARC);
  lv_label_create(root);auto* mute=lv_obj_create(root);lv_obj_remove_style_all(mute);lv_label_create(mute);a->bind_click(mute,7);
  lv_label_create(root);auto* album=lv_label_create(root);lv_label_set_long_mode(album,LV_LABEL_LONG_MODE_DOTS);
  for(unsigned i=0;i<4;++i){if(i==2){auto* d=lv_dropdown_create(root);a->bind_click(d,5000);continue;}auto* b=lv_obj_create(root);lv_obj_remove_style_all(b);lv_obj_remove_flag(b,LV_OBJ_FLAG_SCROLLABLE);lv_label_create(b);a->bind_click(b,8+i); }
  lv_slider_create(root);if(detail){a->exchange->selection_index=1;a->exchange->width=SEEK;a->exchange->height=3000;a->exchange_call(TACTULA_X_BIND_ARC);a->exchange->selection_index=0;}
 }
 if(lv_obj_get_child_count(root)<21)return;
 State s;read(a,s);tactula_native_theme t{};t.size=sizeof(t);if(a->theme_get(&t))return;
 const int w=a->render_width,h=a->render_height;
 const int gap=clampSize(mn(w,h)/16,3,18),m=clampSize(mn(w,h)/14,3,16),W=mx(1,w-2*m),H=mx(1,h-2*m);
 const bool modern=detail||(t.flags&TACTULA_THEME_MODERN)!=0,compact=!detail&&(W<145||H<65);
 const bool tall=!compact&&H>W*5/4&&H>=190,wide=!tall&&W>=300&&W>=H*17/10;
 const bool vol=modern&&!compact&&W>=120&&H>=95&&s.volume>=0&&supports(s,4);
 const bool progress=isfinite(s.position)&&isfinite(s.duration)&&s.duration>0;
 auto c=[&](unsigned i){return lv_obj_get_child(root,i);};
 for(unsigned i=0;i<21;++i)if(i!=SOURCE||!lv_dropdown_is_open(c(SOURCE)))visible(c(i),false);
 const uint32_t accent=a->theme_colour(0x48A5FF);
 auto txt=[&](unsigned i,const char* value,int px,uint32_t rgb,int x,int y,int width,bool center=false){
  auto* o=c(i);visible(o,width>=20);label(a,o,value,px,rgb);lv_obj_set_style_text_align(o,center?LV_TEXT_ALIGN_CENTER:LV_TEXT_ALIGN_LEFT,0);pos(o,x,y,width,px+5);
 };
 auto button=[&](unsigned i,int x,int y,int bw,int bh,int glyphPx=0,bool primary=false){
  auto* b=c(4+i);visible(b,true);pos(b,x,y,bw,bh);
  const char* name=i==0?"mdi:skip-previous":i==1?playbackIcon(s):i==2?"mdi:skip-next":i==3?"mdi:volume-minus":i==4?"mdi:stop":"mdi:volume-plus";
  const char* fb=i==0?"|<":i==1?playbackFallback(s):i==2?">|":i==3?"-":i==4?"[]":"+";
  bool enabled=supports(s,flag(s,i));if(enabled)lv_obj_remove_state(b,LV_STATE_DISABLED);else lv_obj_add_state(b,LV_STATE_DISABLED);
  lv_obj_set_style_radius(b,primary?mn(bw,bh)/2:10,0);lv_obj_set_style_bg_color(b,lv_color_hex(primary?accent:t.button),0);lv_obj_set_style_bg_opa(b,primary||!modern?LV_OPA_COVER:LV_OPA_TRANSP,0);
  icon(a,lv_obj_get_child(b,0),name,fb,glyphPx?glyphPx:controlIcon(mn(bw,bh)),enabled?(primary?t.text_on:t.text):t.muted);
 };
 auto cover=[&](int x,int y,int side){
  auto* o=c(ART);visible(o,side>=16);pos(o,x,y,side,side);
  lv_obj_set_style_radius(o,mn(16,mx(5,side/10)),0);lv_obj_set_style_clip_corner(o,true,0);
  lv_obj_set_style_bg_color(o,lv_color_hex(t.chip),0);lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
  icon(a,lv_obj_get_child(o,1),s.tv?"mdi:television":"mdi:music",s.tv?"TV":"Music",mn(40,mx(14,side/3)),accent);
  artwork(a,o,side,s.available&&strcmp(s.state,"off")&&strcmp(s.state,"standby"));
 };
 const char* headline=s.title[0]?s.title:s.app[0]?s.app:s.name[0]?s.name:"Media player";
 const bool active=s.available&&strcmp(s.state,"off")&&strcmp(s.state,"standby");
 const char* status=s.artist[0]&&s.title[0]?s.artist:active&&s.source[0]&&(s.tv||!s.title[0])?s.source:s.available?s.state:!s.configured?"Select media player":s.pending?"Connecting to player...":"Unavailable";
 if(detail){
  const bool big=W>=650,landscape=W>=H*13/10;
  const bool hasSource=s.features>=0&&supports(s,2048);
  const bool sourceLeft=landscape&&hasSource;
  const int sourceH=big?44:34;
  const int side=landscape?mn(H-(sourceLeft?sourceH+2*gap:28),mn(W*43/100,big?300:184)):mn(100,W/3);
  const int tx=m+side+gap*2,tw=mx(1,W-side-gap*2-30);
  const int left=landscape?tx:m,room=landscape?W-side-gap*2:W;
  const int metaRows=(s.album[0]?3:2);
  int top=landscape?m+12:m+6;
  cover(m,landscape?m+mx(0,(H-side-(sourceLeft?sourceH+gap:0))/2):top,side);
  txt(0,headline,big?28:20,t.text,tx,top,tw);txt(1,status,14,accent,tx,top+30,tw);
  if(s.album[0])txt(ALBUM,s.album,14,t.muted,tx,top+50,tw);
  int y=landscape?top+(metaRows==3?76:58):top+side+12;
  if(progress){y+=9;char time[48];unsigned p=(unsigned)mx(0,mn((int)s.duration,(int)s.position)),d=(unsigned)s.duration;
   auto* seek=c(SEEK);bool enabled=supports(s,2);visible(seek,true);pos(seek,left+8,y,room-16,7);
   if(enabled)lv_obj_add_flag(seek,LV_OBJ_FLAG_CLICKABLE);else lv_obj_remove_flag(seek,LV_OBJ_FLAG_CLICKABLE);
   a->exchange->selection_index=1;bool dragging=!a->exchange_call(TACTULA_X_ARC_DRAG)&&a->exchange->has_progress;
   if(!dragging)lv_slider_set_value(seek,mn(1000,mx(0,(int)(1000*s.position/s.duration))),LV_ANIM_OFF);else p=(unsigned)(s.duration*a->exchange->progress/1000.0f);
   lv_obj_set_style_bg_color(seek,lv_color_hex(t.track),LV_PART_MAIN);lv_obj_set_style_bg_color(seek,lv_color_hex(accent),LV_PART_INDICATOR);lv_obj_set_style_bg_color(seek,lv_color_hex(t.text),LV_PART_KNOB);
   snprintf(time,sizeof(time),"%u:%02u / %u:%02u",p/60,p%60,d/60,d%60);txt(TIME,time,14,t.muted,left,y+13,room);y+=43;
  }
  int controls[9],n=0;if(supports(s,32768)&&s.shuffle>=0)controls[n++]=6;
  for(unsigned i=0;i<3;++i)if(supports(s,flag(s,i)))controls[n++]=i;
  if(supports(s,4096))controls[n++]=4;if(supports(s,262144)&&s.repeat[0])controls[n++]=7;
  if(s.features>=0&&supports(s,!strcmp(s.state,"off")||!strcmp(s.state,"standby")?128:256))controls[n++]=8;
  const int buttonGap=big?10:4;bool hasPlay=false;for(int i=0;i<n;++i)if(controls[i]==1)hasPlay=true;
  const int extra=hasPlay?(big?20:10):0;
  int bs=n?mx(1,mn(big?64:40,(room-buttonGap*(n-1)-extra)/n)):0;
  int rowH=bs+extra,bx=left+(room-n*bs-extra-mx(0,n-1)*buttonGap)/2;
  const int volumeY=m+H-(hasSource&&!sourceLeft?82:40);
  const int lower=vol?volumeY:hasSource&&!sourceLeft?m+H-42:m+H;
  y=mx(y,(y+lower-rowH)/2);
  for(int i=0;i<n;++i){int k=controls[i];if(k<6){int size=bs+(k==1?extra:0);button(k,bx,y+(rowH-size)/2,size,size,controlIcon(bs),k==1);}else{auto* b=c(k==6?SHUFFLE:k==7?REPEAT:POWER);visible(b,true);pos(b,bx,y+(rowH-bs)/2,bs,bs);icon(a,lv_obj_get_child(b,0),k==8?"mdi:power":k==6?"mdi:shuffle":!strcmp(s.repeat,"one")?"mdi:repeat-once":"mdi:repeat",k==8?"P":k==6?"S":"R",24,(k==6?s.shuffle==1:k==7&&strcmp(s.repeat,"off"))?accent:t.text);}bx+=bs+(k==1?extra:0)+buttonGap;}y+=rowH+gap;
  if(vol){y=mx(y,volumeY);auto* slider=c(VOL);visible(slider,true);pos(slider,left+34,y+10,room-90,6);a->exchange->selection_index=0;bool dragging=!a->exchange_call(TACTULA_X_ARC_DRAG)&&a->exchange->has_progress;int value=dragging?a->exchange->progress:s.volume*10;if(!dragging)lv_slider_set_value(slider,value,LV_ANIM_OFF);
   lv_obj_set_style_bg_color(slider,lv_color_hex(t.track),LV_PART_MAIN);lv_obj_set_style_bg_color(slider,lv_color_hex(accent),LV_PART_INDICATOR);lv_obj_set_style_bg_color(slider,lv_color_hex(t.text),LV_PART_KNOB);
   char percent[16];snprintf(percent,sizeof(percent),"%d%%",value/10);txt(VOLTEXT,percent,14,t.text,left+room-48,y,48);lv_obj_set_style_text_align(c(VOLTEXT),LV_TEXT_ALIGN_RIGHT,0);auto* b=c(MUTE);visible(b,true);pos(b,left,y,30,28);if(supports(s,8))lv_obj_remove_state(b,LV_STATE_DISABLED);else lv_obj_add_state(b,LV_STATE_DISABLED);icon(a,lv_obj_get_child(b,0),s.mute==1?"mdi:volume-off":"mdi:volume-high","V",20,t.text);y+=40;}
  if(hasSource){
   auto* d=c(SOURCE);char options[768]={};unsigned used=0,count=0,selected=0;
   for(unsigned i=0;i<32;++i){a->exchange->selection_index=i;if(!attr(a,"source_at"))break;const char* v=a->exchange->value;unsigned len=strlen(v);if(!len||used+len+2>=sizeof(options))break;
    if(!strcmp(v,s.source))selected=i;
    if(count++)options[used++]='\n';
    memcpy(options+used,v,len);used+=len;options[used]=0;
   }
   a->exchange->selection_index=0;
   if(count){
    visible(d,true);pos(d,sourceLeft?m:left,m+H-sourceH,sourceLeft?side:room,sourceH);
    lv_obj_set_style_text_font(d,(const lv_font_t*)a->theme_font(sourceLeft&&!big?12:14),0);
    lv_obj_set_style_text_color(d,lv_color_hex(t.text),0);lv_obj_set_style_bg_color(d,lv_color_hex(t.button),0);lv_obj_set_style_bg_opa(d,LV_OPA_COVER,0);lv_obj_set_style_radius(d,10,0);lv_obj_set_style_border_width(d,1,0);lv_obj_set_style_border_color(d,lv_color_hex(t.border),0);lv_obj_set_style_border_opa(d,LV_OPA_COVER,0);
    if(!lv_dropdown_is_open(d)){if(strcmp(lv_dropdown_get_options(d),options))lv_dropdown_set_options(d,options);lv_dropdown_set_selected(d,selected);}
   }
  }
 }else if(!modern){txt(0,headline,20,t.text,m,m,W);txt(1,status,14,t.muted,m,m+25,W);int y=m+45,bw=mx(1,(W-gap*2)/3),bh=mx(1,(H-45-gap)/2);for(unsigned i=0;i<6;++i)button(i,m+(i%3)*(bw+gap),y+(i/3)*(bh+gap),bw,bh);}
 else if(compact){
  const bool horizontal=W>=H*3/2;const bool play=supports(s,flag(s,1));int bs=play?mn(48,mx(16,H-4)):0;
  if(horizontal){int side=mn(H-4,mx(24,W/4));cover(m,m+(H-side)/2,side);int x=m+side+gap,tw=W-side-gap-(play?bs+gap:0);txt(0,headline,14,t.text,x,m+mx(0,(H-36)/2),tw);if(H>=36)txt(1,status,14,accent,x,m+mx(0,(H-36)/2)+17,tw);if(play)button(1,m+W-bs,m+(H-bs)/2,bs,bs);}
  else{bs=play?mn(42,mx(16,H/3)):0;int side=mn(W-4,H-bs-(play?gap:0));cover(m+(W-side)/2,m,side);if(play)button(1,m+(W-bs)/2,m+H-bs,bs,bs);}
 }else{
  int side=wide?mn(300,mn(H,mn(W*33/100,W-145))):tall?mn(300,mn(W-2*gap,mx(16,H/3))):mn(300,mn(mx(16,H/2),mx(16,W*40/100)));
  side=mx(16,side);
  int tx=wide?m+side+gap*2:tall?m:m+side+gap,tw=tall?W:mx(1,W-(tx-m));
  int controlX=wide?tx:m,controlW=wide?tw:W;
  int controls[8],n=0;const bool extras=detail||(W>=360&&H>=180);if(extras&&supports(s,32768)&&s.shuffle>=0)controls[n++]=6;for(unsigned i=0;i<3;++i)if(supports(s,flag(s,i)))controls[n++]=i;if(!n&&supports(s,4096))controls[n++]=4;if(extras&&supports(s,262144)&&s.repeat[0])controls[n++]=7;
  if(detail&&s.features>=0&&supports(s,!strcmp(s.state,"off")||!strcmp(s.state,"standby")?128:256))controls[n++]=8;
  const int volumeH=vol?clampSize(H/5,24,60):0;
  const int controlGap=wide?clampSize(controlW/16,gap,48):gap;
  const int px=wide&&H>=230&&tw>=300?40:W>=420&&H>=145?28:H>=100&&W>=180?20:14;
  const int subPx=H>=165&&tw>=220?20:14;
  const int subH=subPx+5;
  const int reservedMeta=px+5+subH+(progress?24:0);
  const int roomForControls=H-reservedMeta-(vol?volumeH+gap:0)-gap;
  const int rowLimit=wide?clampSize(H*35/100,24,90):clampSize(H/5,16,72);
  int bs=n?mx(1,mn(mn(rowLimit,mx(16,roomForControls)),(controlW-controlGap*(n-1))/n)):0;
  int metaH=mx(0,H-(n?bs+gap:0)-(vol?volumeH+gap:0));
  cover(tall?m+(W-side)/2:m,m+(wide?(H-side)/2:tall?0:mx(0,(metaH-side)/2)),side);
  int y=tall?m+side+gap:m+mx(0,(metaH-(px+5)-subH-(progress?24:0))/2);
  txt(0,headline,px,t.text,tx,y,tw,tall);y+=px+5;
  if(y+subH<=m+metaH){txt(1,status,subPx,accent,tx,y,tw,tall);y+=subH;}
  if(s.album[0]&&H>=155&&y+subH<=m+metaH){txt(ALBUM,s.album,subPx,t.muted,tx,y,tw,tall);y+=subH;}
  if(progress&&y+7<=m+metaH){
   if(y+24<=m+metaH){char time[48];unsigned p=(unsigned)mx(0,mn((int)s.duration,(int)s.position)),d=(unsigned)s.duration;snprintf(time,sizeof(time),"%u:%02u / %u:%02u",p/60,p%60,d/60,d%60);txt(TIME,time,14,t.muted,tx,y,tw);y+=19;}
   auto* bar=c(3);visible(bar,true);pos(bar,tx,y,tw,5);lv_obj_set_style_bg_color(bar,lv_color_hex(t.track),LV_PART_MAIN);lv_obj_set_style_bg_color(bar,lv_color_hex(accent),LV_PART_INDICATOR);lv_bar_set_value(bar,mn(1000,mx(0,(int)(1000*s.position/s.duration))),LV_ANIM_OFF);y+=5;
  }
  int bottom=m+H-volumeH-(vol?gap:0),by=mx(m,mn(bottom-bs,(y+bottom-bs)/2)),bx=controlX+(controlW-n*bs-mx(0,n-1)*controlGap)/2;
  for(int i=0;i<n;++i){int k=controls[i];if(k<6)button(k,bx,by,bs,bs);else{auto* b=c(k==6?SHUFFLE:k==7?REPEAT:POWER);visible(b,true);pos(b,bx,by,bs,bs);icon(a,lv_obj_get_child(b,0),k==8?"mdi:power":k==6?"mdi:shuffle":!strcmp(s.repeat,"one")?"mdi:repeat-once":"mdi:repeat",k==8?"Power":k==6?"S":"R",controlIcon(bs),(k==8?false:k==6?s.shuffle==1:strcmp(s.repeat,"off")!=0)?accent:t.text);}bx+=bs+controlGap;}
  if(vol){int vy=m+H-volumeH,sw=volumeH,volPx=volumeH>=44?20:14,lw=controlW>=220?volPx*3:42;
   const int trackH=clampSize(volumeH/4,6,15),knobPad=clampSize(volumeH/9,2,7);
   auto* slider=c(VOL);visible(slider,true);pos(slider,controlX+sw+gap,vy+(volumeH-trackH)/2,mx(1,controlW-sw-lw-2*gap),trackH);
   lv_obj_set_style_pad_left(slider,knobPad,LV_PART_KNOB);lv_obj_set_style_pad_right(slider,knobPad,LV_PART_KNOB);lv_obj_set_style_pad_top(slider,knobPad,LV_PART_KNOB);lv_obj_set_style_pad_bottom(slider,knobPad,LV_PART_KNOB);
   lv_obj_set_style_bg_color(slider,lv_color_hex(t.track),LV_PART_MAIN);lv_obj_set_style_bg_color(slider,lv_color_hex(accent),LV_PART_INDICATOR);lv_obj_set_style_bg_color(slider,lv_color_hex(t.text),LV_PART_KNOB);
   bool dragging=!a->exchange_call(TACTULA_X_ARC_DRAG)&&a->exchange->has_progress;
   int value=dragging?a->exchange->progress:s.volume*10;if(!dragging)lv_slider_set_value(slider,value,LV_ANIM_OFF);
   char percent[16];snprintf(percent,sizeof(percent),"%d%%",value/10);txt(VOLTEXT,percent,volPx,t.text,controlX+controlW-lw,vy+(volumeH-volPx-5)/2,lw);lv_obj_set_style_text_align(c(VOLTEXT),LV_TEXT_ALIGN_RIGHT,0);
   auto* mute=c(MUTE);visible(mute,true);pos(mute,controlX,vy,sw,volumeH);if(supports(s,8))lv_obj_remove_state(mute,LV_STATE_DISABLED);else lv_obj_add_state(mute,LV_STATE_DISABLED);icon(a,lv_obj_get_child(mute,0),s.mute==1?"mdi:volume-off":"mdi:volume-high","V",controlIcon(volumeH),t.text);
  }
 }
 a->exchange_call(TACTULA_X_RENDER_DONE);
}
}
extern "C" void app_main(int argc,char** argv){
 if(argc!=1||!argv||!argv[0])return;
 auto* a=(const tactula_native_api*)argv[0];if(a->abi!=TACTULA_NATIVE_ABI||a->size<sizeof(*a)||!a->exchange)return;
 auto& x=*a->exchange;
 if(a->event==TACTULA_NATIVE_START){
  art=(ArtCache*)heap_caps_calloc(1,sizeof(ArtCache),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  put(x.entity,sizeof(x.entity),"media_player");put(x.title,sizeof(x.title),"Media players");x.width=16;
  if(a->exchange_call(TACTULA_X_SETTING_ENTITY))return;
  put(x.module,sizeof(x.module),"media-player");put(x.widget,sizeof(x.widget),"player");
  put(x.title,sizeof(x.title),"Media player");put(x.icon,sizeof(x.icon),"mdi:music");x.width=3;x.height=2;x.has_progress=0;
  if(a->exchange_call(TACTULA_X_REGISTER)||a->exchange_call(TACTULA_X_RENDER_PERSISTENT))return;
  x.width=1000;a->exchange_call(TACTULA_X_RENDER_INTERVAL);x.value[0]=0;a->exchange_call(TACTULA_X_DETAIL_REGISTER);
  put(x.entity,sizeof(x.entity),"media");put(x.title,sizeof(x.title),"Player");a->exchange_call(TACTULA_X_MENU);
 }else if(a->event==TACTULA_NATIVE_STOP){heap_caps_free(art);art=nullptr;}
 else if(a->event==TACTULA_NATIVE_RENDER)render(a);
 else if(a->event==TACTULA_NATIVE_ACTION){
  if(a->action_id>=3000&&a->action_id<=4000){State s;if(!read(a,s)||!supports(s,2)||!isfinite(s.duration)||s.duration<=0)return;
   unsigned seconds=(unsigned)(s.duration*(a->action_id-3000)/1000.0f);put(x.entity,sizeof(x.entity),x.selection);put(x.module,sizeof(x.module),"media_player");put(x.widget,sizeof(x.widget),"media_seek");snprintf(x.value,sizeof(x.value),"{\"seek_position\":%u}",seconds);a->exchange_call(TACTULA_X_HA_SERVICE);return;}
  if(a->action_id>=5000&&a->action_id<5032){State s;if(!read(a,s)||!supports(s,2048))return;
   x.selection_index=a->action_id-5000;if(!attr(a,"source_at"))return;char source[129];put(source,sizeof(source),x.value);if(!strcmp(source,s.source))return;
   const char* selected=source;if(!selected[0])return;char json[129];unsigned n=0;const char* prefix="{\"source\":\"";while(*prefix)json[n++]=*prefix++;for(const char* p=selected;*p;++p){if(n+4>=sizeof(json)||(unsigned char)*p<32)return;if(*p=='"'||*p=='\\')json[n++]='\\';json[n++]=*p;}json[n++]='"';json[n++]='}';json[n]=0;put(x.entity,sizeof(x.entity),x.selection);put(x.module,sizeof(x.module),"media_player");put(x.widget,sizeof(x.widget),"select_source");put(x.value,sizeof(x.value),json);a->exchange_call(TACTULA_X_HA_SERVICE);return;}
  if(a->action_id==11){State s;if(!read(a,s)||s.features<0)return;bool on=!strcmp(s.state,"off")||!strcmp(s.state,"standby");if(!supports(s,on?128:256))return;
   put(x.entity,sizeof(x.entity),x.selection);put(x.module,sizeof(x.module),"media_player");put(x.widget,sizeof(x.widget),on?"turn_on":"turn_off");x.value[0]=0;a->exchange_call(TACTULA_X_HA_SERVICE);return;}
  if(a->action_id==8||a->action_id==9){State s;if(!read(a,s))return;bool shuffle=a->action_id==8;if(!supports(s,shuffle?32768:262144))return;
   put(x.entity,sizeof(x.entity),x.selection);put(x.module,sizeof(x.module),"media_player");put(x.widget,sizeof(x.widget),shuffle?"shuffle_set":"repeat_set");
   if(shuffle)snprintf(x.value,sizeof(x.value),"{\"shuffle\":%s}",s.shuffle==1?"false":"true");else snprintf(x.value,sizeof(x.value),"{\"repeat\":\"%s\"}",!strcmp(s.repeat,"off")?"all":!strcmp(s.repeat,"all")?"one":"off");a->exchange_call(TACTULA_X_HA_SERVICE);return;}
  if(a->action_id==7||(a->action_id>=1000&&a->action_id<=2000)){
   State s;if(!read(a,s))return;bool mute=a->action_id==7;if(!supports(s,mute?8:4))return;
   put(x.entity,sizeof(x.entity),x.selection);put(x.module,sizeof(x.module),"media_player");put(x.widget,sizeof(x.widget),mute?"volume_mute":"volume_set");
   if(mute)snprintf(x.value,sizeof(x.value),"{\"is_volume_muted\":%s}",s.mute==1?"false":"true");else {unsigned v=a->action_id-1000;snprintf(x.value,sizeof(x.value),"{\"volume_level\":%u.%03u}",v/1000,v%1000);}
   a->exchange_call(TACTULA_X_HA_SERVICE);return;
  }
  if(a->action_id<1||a->action_id>6)return;
  State s;unsigned i=a->action_id-1;if(!read(a,s)||!supports(s,flag(s,i)))return;
  put(x.entity,sizeof(x.entity),x.selection);put(x.module,sizeof(x.module),"media_player");put(x.widget,sizeof(x.widget),service(s,i));x.value[0]=0;
  a->exchange_call(TACTULA_X_HA_SERVICE);
 }
}
