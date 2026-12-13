// Included by voice.cpp; all state belongs to this ELF. A host-owned task
// invokes voiceSessionRun and joins it before unloading. Only this task reads
// or writes the conversation state; host report() copies snapshots.
#define ARDUINOJSON_ENABLE_ARDUINO_STRING 0
#define ARDUINOJSON_ENABLE_ARDUINO_STREAM 0
#define ARDUINOJSON_ENABLE_ARDUINO_PRINT 0
#define ARDUINOJSON_ENABLE_STD_STRING 0
#define ARDUINOJSON_ENABLE_STD_STREAM 0
#include <ArduinoJson.h>
#include <cstdarg>
#include "tactula_voice_chime_data.h"
extern "C" void tactula_log(const char*);

namespace voice_session {
constexpr uint32_t RATE=16000,FRAME=960,DRAIN_MS=300;
inline uint32_t nowMs(){return uint32_t(esp_timer_get_time()/1000); }
enum State:uint32_t{Idle,Connecting,Listening,Thinking,Speaking,Error,MicTest};
constexpr size_t MESSAGE_MAX=4096;
struct Session {
 const tactula_session_api* a;
 const tactula_session_config* cfg;
 State state=Idle;
 uint32_t since=0,turns=0,up=0,down=0,msgId=0,pipelineId=0,runId=0,turnFrames=0;
 uint32_t voiced=0,quiet=0,lastReport=0,lastRx=0;
 int handler=-1,carry=-1;
 bool connected=false,sttOpen=false,micOpen=false,inSpeech=false,gotStt=false,ttsDone=false;
 bool ttsOpen=false,wavData=false,noSpeech=false,finished=false,pipelineReady=false;
 char haDeviceId[33]{};
 size_t wavN=0;
 char user[240]{},reply[240]{},error[160]{},convId[192]{},engine[128]{},lang[32]{},voice[128]{};
 char pendingTts[MESSAGE_MAX]{};
 char json[8192]{},response[4096]{};
 uint8_t wav[256]{},buf[1024]{},raw[1+FRAME*2]{};
 int16_t pcm[FRAME]{},speaker[512]{};
 void report(){a->report(state,user,reply,error,turns,up,down);}
 void event(const char* fmt,...){
   char out[160];va_list args;va_start(args,fmt);vsnprintf(out,sizeof(out),fmt,args);va_end(args);
   a->event(out);
 }
 void enter(State next){state=next;since=nowMs();report();}
 void fail(const char* why){strlcpy(error,why,sizeof(error));}
 bool send(JsonDocument& d){
   if(measureJson(d)>=sizeof(json))return false;
   const size_t n=serializeJson(d,json,sizeof(json));return n&&a->ws_send(0,json,n);
 }
 void cue(bool rising){
   const char* choice=rising?cfg->wake_sound:cfg->end_sound;
   if(!strcmp(choice,"silent")){a->cue_status(rising,choice,"skipped",0);return;}
   if(!strcmp(choice,"beep")){
     constexpr size_t half=RATE*90/1000;
     auto* samples=static_cast<int16_t*>(heap_caps_malloc(2*half*sizeof(int16_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
     if(!samples){a->cue_status(rising,choice,"no memory",0);return;}
     for(size_t i=0;i<2*half;++i){
       bool second=i>=half;float hz=second==rising?1320.f:880.f;size_t k=second?i-half:i;
       float env=k<160?k/160.f:half-k<400?(half-k)/400.f:1.f;
       // sin(x) == cos(x - pi/2); reuse the already-exported cosf ABI.
       samples[i]=int16_t(6000.f*env*cosf(6.28318530718f*hz*k/RATE-1.57079632679f));
     }
     size_t n=a->push(samples,2*half);heap_caps_free(samples);a->cue_status(rising,choice,n==2*half?"queued":"short queue",n);return;
   }
   if(!strcmp(choice,"bell")){
     const size_t count=sizeof(kVoiceWakeChime)/sizeof(kVoiceWakeChime[0]);
     size_t n=a->room()>=count?a->push(kVoiceWakeChime,count):0;
     a->cue_status(rising,choice,n==count?"queued":"audio queue full",n);return;
   }
   size_t count=0;auto* samples=a->load_cue(choice,&count);
   if(!samples){a->cue_status(rising,choice,"unavailable",0);return;}
   size_t n=a->room()>=count?a->push(samples,count):0;
   heap_caps_free(samples);a->cue_status(rising,choice,n==count?"queued":"audio queue full",n);
 }
 void closeTts(){if(ttsOpen)a->http_close();ttsOpen=false;}
 // The host supplies its immutable MQTT discovery identity. Resolve against
 // HA on each new session (not on each continuous turn); never guess a room,
 // use a display name, or persist a registry ID across HA/device recreation.
 static bool hexId(const char* value,size_t n){
   for(size_t i=0;i<n;++i){const char ch=value[i];if(!((ch>='0'&&ch<='9')||(ch>='a'&&ch<='f')))return false;}
   return true;
 }
 void resolveDevice(){
   const char* id=cfg->mqtt_identifier;
   if(!memchr(id,0,sizeof(cfg->mqtt_identifier))||strlen(id)!=14||strncmp(id,"tactula_",8)||!hexId(id+8,6)){
     event("HA device identity unavailable");return;
   }
   char query[512];
   // Exact identifier match, with ambiguity rejected. No assumptions about
   // entity IDs, friendly names, current room, or registry size on the ESP.
   const int length=snprintf(query,sizeof(query),
     "{%% set ns = namespace(ids=[]) %%}{%% for entity in integration_entities('mqtt') %%}"
     "{%% set id = device_id(entity) %%}{%% if id and id not in ns.ids and ('mqtt', '%s') in (device_attr(id, 'identifiers') or []) %%}"
     "{%% set ns.ids = ns.ids + [id] %%}{%% endif %%}{%% endfor %%}"
     "{{ ns.ids | first if ns.ids | length == 1 else '' }}",id);
   if(length<0||size_t(length)>=sizeof(query)){event("HA device lookup too long");return;}
   JsonDocument req;req["template"]=query;
   if(measureJson(req)>=sizeof(json)){event("HA device lookup too long");return;}
   serializeJson(req,json,sizeof(json));response[0]=0;
   if(a->http_post("/api/template",json,response,sizeof(response))==200&&
      strlen(response)==32&&hexId(response,32)){
     strlcpy(haDeviceId,response,sizeof(haDeviceId));event("HA device %.32s",haDeviceId);
   }else event("HA device not resolved");
 }
 void startTurn(){
   a->capture(0);float db;while(a->pop(pcm,&db)){}
   gotStt=ttsDone=micOpen=inSpeech=false;voiced=quiet=turnFrames=0;
   handler=-1;sttOpen=true;
   JsonDocument d;d["id"]=runId=++msgId;d["type"]="assist_pipeline/run";
   d["start_stage"]="stt";d["end_stage"]="intent";d["input"]["sample_rate"]=RATE;
   if(cfg->pipeline[0])d["pipeline"]=cfg->pipeline;
   if(haDeviceId[0])d["device_id"]=haDeviceId;
   if(convId[0])d["conversation_id"]=convId;
   if(!send(d)){fail("Could not start Assist pipeline");return;}
   enter(Listening);
 }
 void endTurn(){
   if(state!=Listening)return;
   a->capture(0);if(sttOpen&&handler>=0){uint8_t byte=uint8_t(handler);a->ws_send(1,&byte,1);}
   sttOpen=false;++turns;event("turn end, %u frames",(unsigned)turnFrames);enter(Thinking);
 }
 void finish(bool normal){
   if(finished)return;finished=true;a->capture(0);closeTts();pendingTts[0]=0;
   if(normal&&cfg->chimes&&a->audio_running()&&a->cancelled()!=2){
     cue(false);
     uint32_t start=nowMs();
     while(a->audio_running()&&(a->queued()||nowMs()-a->last_play_ms()<DRAIN_MS)&&nowMs()-start<3000&&a->cancelled()!=2)a->sleep_ms(20);
   }
   a->ws_close();a->audio_stop();enter(normal?Idle:Error);
   char msg[120];snprintf(msg,sizeof(msg),"Voice Assist: session over (%u turns, %u up, %u down)",(unsigned)turns,(unsigned)up,(unsigned)down);tactula_log(msg);
 }
 void nextTurn(){
   if(cfg->continuous)startTurn();
   else{event("one-shot complete");tactula_log("Voice Assist: Single Command complete");finish(true);}
 }
 void onText(const char* payload,size_t n){
   if(!payload||!n||n>16384)return;
   JsonDocument d;if(deserializeJson(d,payload,n))return;
   const char* type=d["type"]|"";
   if(!strcmp(type,"auth_invalid")){fail("Home Assistant refused the token");return;}
   if(!strcmp(type,"auth_ok")){
     JsonDocument req;req["id"]=pipelineId=++msgId;req["type"]="assist_pipeline/pipeline/get";
     if(cfg->pipeline[0])req["pipeline_id"]=cfg->pipeline;
     if(!send(req))fail("Could not request Assist pipeline");return;
   }
   if(!strcmp(type,"result")){
     uint32_t id=d["id"]|0u;if(id!=pipelineId&&id!=runId)return;
     if(!(d["success"]|false)){fail(d["error"]["message"]|"Home Assistant request failed");return;}
     if(id==pipelineId&&state==Connecting){
       JsonObjectConst r=d["result"];
       strlcpy(engine,r["tts_engine"]|"",sizeof(engine));strlcpy(lang,r["tts_language"]|"",sizeof(lang));
       strlcpy(voice,r["tts_voice"]|"",sizeof(voice));event("pipeline %.34s",r["name"]|"");
       // Perform the REST lookup outside the websocket callback.
       pipelineReady=true;
     }return;
   }
   if(strcmp(type,"event")||(d["id"]|0u)!=runId)return;
   JsonObjectConst e=d["event"],data=e["data"];const char* et=e["type"]|"";
   if(!strcmp(et,"run-start")){
     handler=data["runner_data"]["stt_binary_handler_id"]|-1;
     if(handler<0||handler>255){fail("Invalid STT handler");return;}
     const char* conv=data["conversation_id"].as<const char*>();if(conv)strlcpy(convId,conv,sizeof(convId));
   }else if(!strcmp(et,"stt-vad-start")){
     if(state==Listening&&!inSpeech){inSpeech=true;event("HA heard speech");}
   }else if(!strcmp(et,"stt-vad-end")){
     if(state==Listening){event("HA VAD end");endTurn();}
   }else if(!strcmp(et,"stt-end")){
     gotStt=true;strlcpy(user,data["stt_output"]["text"]|"",sizeof(user));event("STT %.36s",user);report();
     if(state==Listening)endTurn();
   }else if(!strcmp(et,"intent-end")){
     JsonObjectConst out=data["intent_output"];const char* conv=out["conversation_id"].as<const char*>();
     if(conv)strlcpy(convId,conv,sizeof(convId));
     const char* speech=out["response"]["speech"]["plain"]["speech"]|"";
     strlcpy(reply,speech,sizeof(reply));event("reply %.34s",speech);report();
     if(*speech&&(engine[0]||cfg->external_reply))strlcpy(pendingTts,speech,sizeof(pendingTts));else ttsDone=true;
   }else if(!strcmp(et,"error")){
     const char* code=data["code"]|"";event("error %.36s",code);
     if(!strcmp(code,"stt-no-text-recognized"))noSpeech=true;else fail(data["message"]|code);
   }
 }
 void onWs(uint32_t kind,const char* p,size_t n){
   if(kind==1)connected=true;
   else if(kind==2){if(connected&&!finished)fail("Home Assistant disconnected");connected=false;}
   else if(kind==3)onText(p,n);
   else if(kind==4)event("socket error");
 }
 bool openTts(){
   JsonDocument req;req["engine_id"]=engine;req["message"]=pendingTts;
   if(lang[0])req["language"]=lang;
   JsonObject o=req["options"].to<JsonObject>();if(voice[0])o["voice"]=voice;
   o["preferred_format"]="wav";o["preferred_sample_rate"]=RATE;o["preferred_sample_channels"]=1;o["preferred_sample_bytes"]=2;
   if(measureJson(req)>=sizeof(json))return false;
   serializeJson(req,json,sizeof(json));
   if(a->http_post("/api/tts_get_url",json,response,sizeof(response))!=200)return false;
   JsonDocument r;if(deserializeJson(r,response))return false;
   const char* path=r["path"]|"";
   if(strncmp(path,"/api/tts_proxy/",15)||strchr(path,'\r')||strchr(path,'\n'))return false;
   if(a->http_get(path)!=200)return false;
   ttsOpen=true;lastRx=nowMs();wavN=0;wavData=false;carry=-1;return true;
 }
 int wavOffset(){
   if(wavN<12)return 0;
   if(memcmp(wav,"RIFF",4)||memcmp(wav+8,"WAVE",4))return -1;
   size_t i=12;bool fmt=false;
   while(i+8<=wavN){
     uint32_t n;memcpy(&n,wav+i+4,4);
     if(!memcmp(wav+i,"data",4))return fmt?int(i+8):-1;
     if(n>sizeof(wav)||i+8+n>sizeof(wav))return -1;
     if(i+8+n>wavN)return 0;
     if(!memcmp(wav+i,"fmt ",4)&&n>=16){
       uint16_t format,ch,bits;uint32_t rate;
       memcpy(&format,wav+i+8,2);memcpy(&ch,wav+i+10,2);memcpy(&rate,wav+i+12,4);memcpy(&bits,wav+i+22,2);
       fmt=format==1&&ch==1&&rate==RATE&&bits==16;
     }
     i+=8+n+(n&1);
   }return wavN>=sizeof(wav)?-1:0;
 }
 void pushPcm(const uint8_t* p,size_t n){
   size_t k=0;
   if(carry>=0&&n){speaker[k++]=int16_t(carry|(p[0]<<8));carry=-1;++p;--n;}
   while(n>=2){speaker[k++]=int16_t(p[0]|(p[1]<<8));p+=2;n-=2;
     if(k==sizeof(speaker)/sizeof(speaker[0])){a->push(speaker,k);k=0;}}
   if(n)carry=p[0];if(k)a->push(speaker,k);
   if(state==Thinking)enter(Speaking);
 }
 void pumpTts(){
   for(unsigned round=0;ttsOpen&&round<8;++round){
     size_t want=sizeof(buf),room=a->room()*2;
     if(want>room)want=room;if(!want)return;
     int got=a->http_read(buf,want);
     if(got<=0){if(got<0||nowMs()-lastRx>3000){closeTts();ttsDone=true;event("TTS end");}return;}
     lastRx=nowMs();++down;const uint8_t* p=buf;size_t n=got;
     if(!wavData){
       size_t take=n<sizeof(wav)-wavN?n:sizeof(wav)-wavN;
       memcpy(wav+wavN,p,take);wavN+=take;p+=take;n-=take;
       int off=wavOffset();
       if(off<0){closeTts();ttsDone=true;event("TTS is not 16 kHz mono WAV");return;}
       if(!off)continue;wavData=true;pushPcm(wav+off,wavN-off);
     }if(n)pushPcm(p,n);
   }
 }
 void pumpMic(){
   float db;
   while(a->pop(pcm,&db)){
     if(state!=Listening)continue;
     bool speech=a->floor_ready()&&db>a->floor()+9.f&&db>-60.f;
     if(speech){++voiced;quiet=0;if(voiced>=3&&!inSpeech){inSpeech=true;event("speech %.1f dB, floor %.1f",db,a->floor());}}
     else{++quiet;if(!inSpeech)voiced=0;}
     if(sttOpen&&handler>=0){raw[0]=uint8_t(handler);memcpy(raw+1,pcm,FRAME*2);if(a->ws_send(1,raw,sizeof(raw)))++up;}
     ++turnFrames;if(inSpeech&&(quiet*60>=cfg->end_pause_ms||turnFrames*60>=20000))endTurn();
   }
 }
 void tick(){
   if(error[0]){finish(false);return;}
   if(state==Connecting&&pipelineReady){
     pipelineReady=false;resolveDevice();
     if(a->cancelled())return;
     if(cfg->chimes)cue(true);startTurn();
     if(error[0]){finish(false);return;}
   }
   if(noSpeech){noSpeech=false;if(state==Thinking||state==Listening){if(cfg->continuous)startTurn();else{finish(true);return;}}}
   if(pendingTts[0]){
     if(cfg->external_reply){
       // Only the spoken response is delegated. Wake/end cues still use the
       // local PCM queue; no local TTS download, no continuous turn.
       if(!a->publish_reply(pendingTts,strlen(pendingTts))){fail("External reply MQTT unavailable");}
       else event("External reply queued");
       ttsDone=true;
     }else if(!openTts()){event("TTS URL/audio request failed");ttsDone=true;}
     pendingTts[0]=0;
     if(error[0]){finish(false);return;}
   }
   pumpTts();uint32_t now=nowMs();
   if(state==Connecting&&now-since>10000){fail(connected?"No Assist hello":"Home Assistant not reachable");finish(false);}
   else if(state==Listening&&!micOpen){
     if(handler>=0&&!a->queued()&&now-a->last_play_ms()>DRAIN_MS){micOpen=true;a->capture(1);since=now;event("mic open");}
     else if(now-since>10000){fail("Assist did not open STT");finish(false);}
   }else if(state==Listening&&!inSpeech&&now-since>cfg->idle_sec*1000u)finish(true);
   else if(state==Thinking&&!gotStt&&!ttsDone&&!ttsOpen&&now-since>15000){if(cfg->continuous)startTurn();else finish(true);}
   else if((state==Thinking||state==Speaking)&&ttsDone&&!a->queued()&&now-a->last_play_ms()>DRAIN_MS)nextTurn();
   else if(state==Thinking&&now-since>60000){fail("No reply from Home Assistant");finish(false);}
   if(now-lastReport>=200){lastReport=now;report();}
 }
};
Session* active=nullptr;
void eventCallback(uint32_t kind,const char* bytes,size_t n){if(active)active->onWs(kind,bytes,n);}
}
static void voiceSessionRun(const tactula_session_api* a,const tactula_session_config* cfg){
 using namespace voice_session;
 // Old hosts have the same prefix but lack the optional identity field.
 if(!a||!cfg||a->size<offsetof(tactula_session_api,publish_reply)||cfg->size<offsetof(tactula_session_config,mqtt_identifier))return;
 void* memory=heap_caps_malloc(sizeof(Session),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
 if(!memory){a->report(Error,"","","No conversation memory",0,0,0);return;}
 auto* s=new(memory) Session{};
 // Conversation timing and cue defaults are extension policy, not firmware policy.
 tactula_session_config effective{};
 memcpy(&effective,cfg,cfg->size<sizeof(effective)?cfg->size:sizeof(effective));
 // Ignore a partial optional field from any intermediate host version.
 if(cfg->size<offsetof(tactula_session_config,external_reply))effective.mqtt_identifier[0]=0;
 if(cfg->size<offsetof(tactula_session_config,announcement_text)||a->size<sizeof(*a)||!a->publish_reply)effective.external_reply=0;
 if(cfg->size<sizeof(effective))effective.announcement_text[0]=0;
 effective.announcement_text[sizeof(effective.announcement_text)-1]=0;
 if(effective.external_reply)effective.continuous=0;
 effective.idle_sec=8;effective.end_pause_ms=1100;effective.chimes=1;
 s->a=a;s->cfg=&effective;active=s;
 if(effective.announcement_text[0]){
   effective.chimes=0;effective.continuous=0;
   if(a->cancelled())s->enter(Idle);
   else if(effective.external_reply){
     // Reuse the device-scoped reply event; HA owns the external player.
     if(a->publish_reply(effective.announcement_text,strlen(effective.announcement_text))){s->event("Announcement delegated");s->enter(Idle);}
     else{s->fail("External announcement MQTT unavailable");s->enter(Error);}
   }else{
     s->enter(Connecting);
     // Authenticate and get the selected pipeline's exact TTS voice. No
     // Assist run, STT, room lookup, capture, cues or screen notification.
     if(!a->ws_open())s->fail("Cannot connect to Home Assistant");
     const uint32_t connectedAt=nowMs();
     while(!s->error[0]&&!s->pipelineReady&&!a->cancelled()&&nowMs()-connectedAt<10000){a->ws_poll(eventCallback);a->sleep_ms(10);}
     a->ws_close();
     if(!a->cancelled()&&!s->error[0]){
       if(!s->pipelineReady||!s->engine[0])s->fail("Assist pipeline TTS unavailable");
       else if(!a->audio_start(effective.pga,effective.boost_db))s->fail("Announcement audio is busy");
       else{
         a->capture(0);strlcpy(s->pendingTts,effective.announcement_text,sizeof(s->pendingTts));
         s->enter(Thinking);
         if(!s->openTts())s->fail("Announcement TTS request failed");
         const uint32_t started=nowMs();
         while(!s->error[0]&&!a->cancelled()&&a->audio_running()&&nowMs()-started<90000){
           s->pumpTts();
           if(s->ttsDone&&!a->queued()&&nowMs()-a->last_play_ms()>DRAIN_MS)break;
           a->sleep_ms(5);
         }
         if(!a->cancelled()&&(!s->ttsDone||!s->wavData||!a->audio_running()||a->queued()))s->fail("Announcement audio incomplete");
         if(a->cancelled()||s->error[0])a->flush();
       }
     }
     s->finish(!s->error[0]);
   }
 }else if(a->cancelled()){s->enter(Idle);}
 else if(!a->audio_start(cfg->pga,cfg->boost_db)){s->fail("Audio is busy");s->enter(Error);}
 else if(cfg->mic_test){
   s->enter(MicTest);uint32_t start=nowMs();
   while(!a->cancelled()&&a->audio_running()&&nowMs()-start<20000)a->sleep_ms(20);
   a->audio_stop();s->enter(Idle);
 }else{
   tactula_log(effective.continuous?"Voice Assist: conversation mode=continuous":"Voice Assist: conversation mode=one-shot");
   s->enter(Connecting);
   if(!a->ws_open()){s->fail("Cannot connect to Home Assistant");s->finish(false);}
   while(!s->finished){
     if(a->cancelled()){a->flush();for(unsigned i=0;i<10&&a->queued()&&a->cancelled()!=2;++i)a->sleep_ms(10);s->finish(true);break;}
     if(!a->audio_running()){s->fail("Audio engine stopped");s->finish(false);break;}
     a->ws_poll(eventCallback);s->pumpMic();s->tick();a->sleep_ms(5);
   }
 }
 active=nullptr;s->~Session();heap_caps_free(memory);
}
