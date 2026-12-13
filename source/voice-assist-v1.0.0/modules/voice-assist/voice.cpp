// Streaming microWakeWord v2 port from Tactula's existing wake_word.cpp.
// TensorFlow and the frontend are linked privately into this native ELF.
#include "tactula_module_sdk.h"
#include <lvgl.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <frontend.h>
#include <frontend_util.h>
#include <tensorflow/lite/micro/micro_interpreter.h>
#include <tensorflow/lite/micro/micro_mutable_op_resolver.h>
#include <tensorflow/lite/micro/micro_resource_variable.h>
#if __has_include(<tensorflow/lite/micro/schema/schema_generated.h>)
#include <tensorflow/lite/micro/schema/schema_generated.h>
#elif __has_include(<tensorflow/lite/schema/schema_generated.h>)
#include <tensorflow/lite/schema/schema_generated.h>
#endif
#include <new>
#include <cstdio>
#include <cstring>
#include <cmath>
// Session protocol and VAD are compiled into this ELF, not the core.
#include "session.inc"
#include "settings.inc"
extern "C" void tactula_log(const char*);
namespace {
using Ops=tflite::MicroMutableOpResolver<20>;
constexpr unsigned caps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
constexpr size_t VAR_BYTES=32768, MODEL_MAX=256*1024, FRAME=960;
// POD ownership: explicitly free every allocation in STOP/error, no ELF
// static constructors/destructors. The registered PCM callback is joined
// before any of these allocations are released.
struct Buffer {
 void* base;
 void release(){heap_caps_free(base);base=nullptr;}
 void allocate(size_t n){release();base=heap_caps_malloc(n+15,caps);}
 uint8_t* ptr() const{return base?reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(base)+15)&~uintptr_t(15)):nullptr;}
};
Buffer modelStorage{},tensorStorage{},varStorage{},opsStorage{},interpreterStorage{};
uint8_t *modelBytes=nullptr,*tensorArena=nullptr,*varArena=nullptr;
tflite::MicroInterpreter* interpreter=nullptr;
Ops* ops=nullptr;
FrontendState frontend{};
bool frontendAllocated=false,ready=false,failed=false,listening=false,haveEpoch=false;
uint8_t stride=0,slice=0,cutoffQ=127,windowSize=5,pos=0,recent[20]={},score=0,peakScore=0;
uint16_t warmup=0;
// 84 x 60 ms = ~5 seconds of recent wake input, long enough for UI polling.
constexpr size_t DIAG_FRAMES=84;
struct DiagnosticFrame { uint16_t peak,clipped; uint8_t score,raw; };
DiagnosticFrame diag[DIAG_FRAMES]{};
size_t diagPos=0,diagCount=0;
uint8_t frameScore=0,frameRaw=0,recentScore=0,recentRaw=0;
uint32_t recentPeak=0,recentClipped=0;
uint32_t invokes=0,detections=0,maxUs=0,maxFrameUs=0,frames=0,epoch=0,dropped=0;
uint32_t lastReport=0;
int previousPreference=-1;
uint32_t loadedCutoff=0; // main-loop only; worker owns cutoffQ while listening
uint32_t retryTicks=0;
// The worker owns inference state while listening; main-loop rendering
// only reads these aligned, atomically published counters. No shared strings
// or model pointers are read by the UI during inference.
struct Published {
  uint32_t frames,invokes,detections,maxUs,maxFrameUs,dropped,score,peak,warmup,recentScore,recentRaw,recentPeak,recentClipped,recentSamples;
};
Published published{};
static_assert(__atomic_always_lock_free(sizeof(uint32_t),nullptr),"P4 stats require lock-free 32-bit atomics");
void publishStats(){
  __atomic_store_n(&published.invokes,invokes,__ATOMIC_RELAXED);
  __atomic_store_n(&published.detections,detections,__ATOMIC_RELAXED);
  __atomic_store_n(&published.maxUs,maxUs,__ATOMIC_RELAXED);
  __atomic_store_n(&published.maxFrameUs,maxFrameUs,__ATOMIC_RELAXED);
  __atomic_store_n(&published.dropped,dropped,__ATOMIC_RELAXED);
  __atomic_store_n(&published.score,uint32_t(score),__ATOMIC_RELAXED);
  __atomic_store_n(&published.peak,uint32_t(peakScore),__ATOMIC_RELAXED);
  __atomic_store_n(&published.warmup,uint32_t(warmup),__ATOMIC_RELAXED);
  __atomic_store_n(&published.recentScore,uint32_t(recentScore),__ATOMIC_RELAXED);
  __atomic_store_n(&published.recentRaw,uint32_t(recentRaw),__ATOMIC_RELAXED);
  __atomic_store_n(&published.recentPeak,recentPeak,__ATOMIC_RELAXED);
  __atomic_store_n(&published.recentClipped,recentClipped,__ATOMIC_RELAXED);
  __atomic_store_n(&published.recentSamples,uint32_t(diagCount*FRAME),__ATOMIC_RELAXED);
  __atomic_store_n(&published.frames,frames,__ATOMIC_RELEASE);
}
uint32_t readStat(const uint32_t& value){return __atomic_load_n(&value,__ATOMIC_ACQUIRE);}
char status[129]="Tap to start listening";
bool wakeReset();
void put(char* dst,size_t n,const char* value){snprintf(dst,n,"%s",value);}
void wakeUnload(){
 ready=false;
 if(interpreter){interpreter->~MicroInterpreter();interpreter=nullptr;}
 if(ops){ops->~Ops();ops=nullptr;}
 if(frontendAllocated){FrontendFreeStateContents(&frontend);frontendAllocated=false;}
 frontend={};
 interpreterStorage.release();opsStorage.release();modelStorage.release();tensorStorage.release();varStorage.release();
 modelBytes=tensorArena=varArena=nullptr;
}
bool wakeLoad(const tactula_native_api* a){
 wakeUnload();failed=false;invokes=detections=maxUs=maxFrameUs=frames=dropped=0;peakScore=score=0;warmup=0;haveEpoch=false;
 diagPos=diagCount=0;frameScore=frameRaw=recentScore=recentRaw=0;recentPeak=recentClipped=0;memset(diag,0,sizeof(diag));
 auto fail=[&](const char* why){put(status,sizeof(status),why);wakeUnload();failed=true;return false;};
 uint32_t settings[4]={};
 int size=a->wake_model_read(nullptr,0,settings);
 if(size<8||size>int(MODEL_MAX))return fail("Upload a wake-word model in Voice settings");
 modelStorage.allocate(size);opsStorage.allocate(sizeof(Ops));interpreterStorage.allocate(sizeof(tflite::MicroInterpreter));
 modelBytes=modelStorage.ptr();
 if(!modelBytes||!opsStorage.ptr()||!interpreterStorage.ptr())return fail("No model memory");
 if(a->wake_model_read(modelBytes,size,settings)!=size||memcmp(modelBytes+4,"TFL3",4))return fail("Invalid model data");
 flatbuffers::Verifier verifier(modelBytes,size);
 if(!tflite::VerifyModelBuffer(verifier))return fail("Invalid TFLite model");
 uint32_t cutoff=settings[0],window=settings[1],step=settings[2],arena=settings[3];
 if(cutoff<1||cutoff>100||window<1||window>20||step<5||step>30||arena<16000||arena>131072)return fail("Invalid manifest settings");
  auto* model=tflite::GetModel(modelBytes);
  if(model->version()!=TFLITE_SCHEMA_VERSION)return fail("Unsupported model schema");
  ops=new(opsStorage.ptr()) Ops;

  const TfLiteStatus registered[]={ops->AddCallOnce(),ops->AddVarHandle(),ops->AddReshape(),ops->AddReadVariable(),
    ops->AddStridedSlice(),ops->AddConcatenation(),ops->AddAssignVariable(),ops->AddConv2D(),ops->AddMul(),ops->AddAdd(),
    ops->AddMean(),ops->AddFullyConnected(),ops->AddLogistic(),ops->AddQuantize(),ops->AddDepthwiseConv2D(),
    ops->AddAveragePool2D(),ops->AddMaxPool2D(),ops->AddPad(),ops->AddPack(),ops->AddSplitV()};
  for(auto s:registered)if(s!=kTfLiteOk)return fail("Operator registration failed");
  size_t arenaSize=arena*2;
  if(arenaSize<128*1024)arenaSize=128*1024;
  tensorStorage.allocate(arenaSize); varStorage.allocate(VAR_BYTES);
  tensorArena=tensorStorage.ptr();varArena=varStorage.ptr();
  if(!tensorArena||!varArena)return fail("No tensor arena memory");
  auto* allocator=tflite::MicroAllocator::Create(varArena,VAR_BYTES);
  auto* resources=allocator?tflite::MicroResourceVariables::Create(allocator,20):nullptr;
  if(!resources)return fail("No resource variable memory");
  interpreter=new(interpreterStorage.ptr()) tflite::MicroInterpreter(model,*ops,tensorArena,arenaSize,resources);
  if(interpreter->AllocateTensors()!=kTfLiteOk)return fail("Cannot allocate model tensors");
  auto* in=interpreter->input(0);auto* out=interpreter->output(0);
  if(!in||!out||!in->dims||!out->dims||in->type!=kTfLiteInt8||in->dims->size!=3||in->dims->data[0]!=1||
    in->dims->data[1]<1||in->dims->data[1]>16||in->dims->data[2]!=40||
    in->params.scale<=0||out->type!=kTfLiteUInt8||out->dims->size!=2||
    out->dims->data[0]!=1||out->dims->data[1]!=1)return fail("Model is not compatible microWakeWord v2");
  stride=in->dims->data[1];cutoffQ=(uint8_t)(cutoff*255/100);windowSize=window;loadedCutoff=cutoff;
  FrontendConfig cfg{};FrontendFillConfigWithDefaults(&cfg);
  cfg.window.size_ms=30;cfg.window.step_size_ms=step;
  cfg.filterbank.num_channels=40;cfg.filterbank.lower_band_limit=125;cfg.filterbank.upper_band_limit=7500;
  cfg.noise_reduction.smoothing_bits=10;cfg.noise_reduction.even_smoothing=.025f;
  cfg.noise_reduction.odd_smoothing=.06f;cfg.noise_reduction.min_signal_remaining=.05f;
  cfg.pcan_gain_control.enable_pcan=true;cfg.pcan_gain_control.strength=.95f;
  cfg.pcan_gain_control.offset=80;cfg.pcan_gain_control.gain_bits=21;
  cfg.log_scale.enable_log=true;cfg.log_scale.scale_shift=6;
  frontendAllocated=true;
  if(!FrontendPopulateState(&cfg,&frontend,16000))return fail("Cannot initialise audio frontend");
  ready=true;
  if(!wakeReset())return fail("Cannot reset model");
  return true;
}

bool wakeReset(){
  if(!ready)return false;
  FrontendReset(&frontend);slice=pos=0;warmup=0;memset(recent,0,sizeof(recent));score=0;
  if(interpreter->Reset()!=kTfLiteOk){failed=true;return false;}return true;
}
bool wakeProcess(const int16_t* samples,size_t count){
  if(!ready||failed)return false;
  auto* in=interpreter->input(0);
  while(count){
    size_t consumed=0;
    auto features=FrontendProcessSamples(&frontend,samples,count,&consumed);
    if(!consumed||consumed>count)break;
    samples+=consumed;count-=consumed;
    if(features.size!=40)continue;
    for(size_t i=0;i<40;i++){
      int32_t q=(int32_t)lroundf(features.values[i]/(25.6f*in->params.scale))+in->params.zero_point;
      in->data.int8[slice*40+i]=(int8_t)(q<-128?-128:q>127?127:q);
    }
    if(++slice<stride)continue;
    slice=0;int64_t t=esp_timer_get_time();
    if(interpreter->Invoke()!=kTfLiteOk){failed=true;return false;}
    uint32_t elapsed=(uint32_t)(esp_timer_get_time()-t);if(elapsed>maxUs)maxUs=elapsed;
    ++invokes;uint8_t p=interpreter->output(0)->data.uint8[0];recent[pos]=p;pos=(pos+1)%windowSize;
    uint32_t sum=0;for(uint8_t i=0;i<windowSize;i++)sum+=recent[i];
    score=sum/windowSize;
    if(score>peakScore)peakScore=score;
    if(score>frameScore)frameScore=score;
    if(p>frameRaw)frameRaw=p;
    if(warmup<100){if(p<cutoffQ)++warmup;continue;}
    if(sum>uint32_t(cutoffQ)*windowSize){++detections;return true;}
  }
  return false;
}

void stop(const tactula_native_api* a,const char* reason){
 if(listening)a->wake_listen(0);
 listening=false;wakeUnload();put(status,sizeof(status),reason);tactula_log(status);
}
void start(const tactula_native_api* a){
 if(listening)return;
 if(!wakeLoad(a)){publishStats();tactula_log(status);return;}
 publishStats();
 if(a->wake_listen(1)!=0){wakeUnload();put(status,sizeof(status),"Waiting for microphone to become available");tactula_log(status);return;}
 listening=true;put(status,sizeof(status),"Listening for wake word");tactula_log("Voice Assist: real model loaded, listening");
 lastReport=0;
}
// The firmware supplies a borrowed, contiguous PCM frame. No host API,
// LVGL or storage calls are made from this worker callback.
int processFrame(const int16_t* pcm,size_t count,uint32_t nextEpoch,uint32_t nextDropped){
 if(!pcm||count!=FRAME||!ready||failed)return -1;
 int64_t before=esp_timer_get_time();
 dropped=nextDropped;
 if(!haveEpoch||epoch!=nextEpoch){
   epoch=nextEpoch;haveEpoch=true;
   if(!wakeReset()){tactula_log("Voice Assist: model reset failed");return -1;}
 }
 ++frames;
 frameScore=frameRaw=0;
 bool detected=wakeProcess(pcm,count);
 // Measure the exact mono PCM delivered to inference; do not alter it.
 DiagnosticFrame d{};d.score=frameScore;d.raw=frameRaw;
 for(size_t i=0;i<count;++i){const int32_t sample=pcm[i];const uint32_t mag=sample<0?-sample:sample;
   if(mag>d.peak)d.peak=mag;
   if(sample==32767||sample==-32768)++d.clipped;
 }
 diag[diagPos]=d;diagPos=(diagPos+1)%DIAG_FRAMES;if(diagCount<DIAG_FRAMES)++diagCount;
 recentScore=recentRaw=0;recentPeak=recentClipped=0;
 for(size_t i=0;i<diagCount;++i){const auto& f=diag[i];
   if(f.score>recentScore)recentScore=f.score;if(f.raw>recentRaw)recentRaw=f.raw;
   if(f.peak>recentPeak)recentPeak=f.peak;recentClipped+=f.clipped;
 }
 uint32_t elapsed=(uint32_t)(esp_timer_get_time()-before);if(elapsed>maxFrameUs)maxFrameUs=elapsed;
 publishStats();
 if(failed){tactula_log("Voice Assist: model inference failed");return -1;}
 if(detected)haveEpoch=false;
 return detected?1:0;
}
void reportStats(){
 const uint32_t count=readStat(published.frames);
 if(count-lastReport>=50){
   lastReport=count;char msg[160];
   snprintf(msg,sizeof(msg),"Voice Assist: frames=%lu invokes=%lu peak=%u max_invoke_us=%lu max_frame_us=%lu dropped=%lu",
    (unsigned long)count,(unsigned long)readStat(published.invokes),(unsigned)readStat(published.peak),
    (unsigned long)readStat(published.maxUs),(unsigned long)readStat(published.maxFrameUs),(unsigned long)readStat(published.dropped));
   tactula_log(msg);
 }
}

}
extern "C" __attribute__((visibility("default"))) void app_main(int argc,char** argv){
 if(argc!=1||!argv||!argv[0])return;
 auto* a=(const tactula_native_api*)argv[0];
 if(a->abi!=TACTULA_NATIVE_ABI||a->size<sizeof(*a)||!a->exchange||!a->wake_model_read||!a->wake_listen||!a->wake_frame||!a->wake_detected||!a->wake_preference||!a->wake_set_enabled||!a->wake_validation_result||!a->wake_worker_register||!a->session_register||!a->voice_settings_register)return;
 auto& x=*a->exchange;
 if(a->event==TACTULA_NATIVE_START){
   previousPreference=-1;retryTicks=0;
   // Signal support for persisted host preferences during START. Older ELF
   // binaries never make this call and must not be mistaken for this build.
   int saved=a->wake_preference();
   if(saved<0||a->wake_worker_register(processFrame)!=0||a->session_register(voiceSessionRun)!=0||a->voice_settings_register(voiceSettingsControl)!=0)return;
   tactula_log("Voice Assist: module-owned conversation and inference loaded");
   put(status,sizeof(status),saved?"Starting saved listener":"Tap to start listening");
   put(x.module,sizeof(x.module),"voice-assist");put(x.widget,sizeof(x.widget),"voice");put(x.title,sizeof(x.title),"Voice Assist");put(x.icon,sizeof(x.icon),"mdi:microphone");
   x.width=3;x.height=2;x.has_progress=0;
   if(a->exchange_call(TACTULA_X_REGISTER)||a->exchange_call(TACTULA_X_RENDER_PERSISTENT))return;
   x.width=500;a->exchange_call(TACTULA_X_RENDER_INTERVAL);
   put(x.entity,sizeof(x.entity),"configuration");put(x.title,sizeof(x.title),"Voice");
   a->exchange_call(TACTULA_X_MENU);
 }else if(a->event==TACTULA_NATIVE_ACTION&&a->action_id==1){
   int desired=a->wake_preference();
   if(desired<0||a->wake_set_enabled(desired?0:1)!=0){put(status,sizeof(status),"Cannot save listening preference");return;}
   previousPreference=desired?0:1;retryTicks=0;
   if(previousPreference==0)stop(a,"Listening stopped - tap to start");else start(a);
 }else if(a->event==TACTULA_NATIVE_TICK){
   int desired=a->wake_preference();
   if(desired<0)return;
   if(desired!=previousPreference){
     previousPreference=desired;retryTicks=0;
     tactula_log(desired?"Voice Assist: saved listening enabled":"Voice Assist: saved listening disabled");
   }
   if(!desired){if(listening)stop(a,"Listening stopped - tap to start");}
   else if(listening&&loadedCutoff!=savedVoicePrefs.cutoff){
     // Join the worker before touching its model; invalidate queued PCM.
     // The normal retry path restarts once the microphone is available.
     stop(a,"Applying wake-word detection threshold");retryTicks=0;
   }else if(!listening){
     // Avoid repeating SD reads/model allocation on every dashboard loop.
     if(retryTicks==0){start(a);retryTicks=10;}else --retryTicks;
   }
   if(listening)reportStats();
 }else if(a->event==TACTULA_NATIVE_MODEL_VALIDATE){
   uint32_t settings[4]={};int size=a->wake_model_read(nullptr,0,settings);Buffer candidate{};bool valid=false;
   if(size>=8&&size<=int(MODEL_MAX)){
     candidate.allocate(size);auto* data=candidate.ptr();
     if(data&&a->wake_model_read(data,size,settings)==size&&!memcmp(data+4,"TFL3",4)){
       flatbuffers::Verifier verifier(data,size);valid=tflite::VerifyModelBuffer(verifier)&&tflite::GetModel(data)->version()==TFLITE_SCHEMA_VERSION;
     }
   }
   candidate.release();a->wake_validation_result(valid?1:0);
 }else if(a->event==TACTULA_NATIVE_WEB_STATUS){
   auto emit=[&](const char* key,const char* label,uint32_t value){
     put(x.module,sizeof(x.module),"wake");put(x.widget,sizeof(x.widget),key);put(x.title,sizeof(x.title),label);
     put(x.entity,sizeof(x.entity),"text");x.secondary[0]=0;x.progress=-1;snprintf(x.value,sizeof(x.value),"%lu",(unsigned long)value);
     a->exchange_call(TACTULA_X_LIVE);
   };
   emit("frames","Frames",readStat(published.frames));emit("inferences","Inferences",readStat(published.invokes));
   emit("detections","Detections",readStat(published.detections));emit("score","Score",readStat(published.score)*100/255);
   emit("peak","Peak",readStat(published.peak)*100/255);emit("warmup","Warm-up",readStat(published.warmup));
   emit("max_inference_us","Maximum inference",readStat(published.maxUs));emit("max_frame_us","Maximum frame",readStat(published.maxFrameUs));
   emit("dropped","Dropped",readStat(published.dropped));
   emit("recent_score","Recent smoothed peak",readStat(published.recentScore)*100/255);
   emit("recent_raw","Recent raw peak",readStat(published.recentRaw)*100/255);
   emit("recent_pcm_peak","Recent PCM peak",readStat(published.recentPeak));
   emit("recent_clipped","Recent clipped samples",readStat(published.recentClipped));
   emit("recent_samples","Recent samples",readStat(published.recentSamples));
 }else if(a->event==TACTULA_NATIVE_RENDER){
   auto* parent=(lv_obj_t*)a->render_parent;if(!parent)return;
   auto* label=lv_obj_get_child(parent,0);
   if(!label){label=lv_label_create(parent);lv_obj_add_flag(label,LV_OBJ_FLAG_CLICKABLE);lv_label_set_long_mode(label,LV_LABEL_LONG_WRAP);}
   if(a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT)a->bind_click(label,1);
   char headline[129];put(headline,sizeof(headline),status);
   if(listening)snprintf(headline,sizeof(headline),"Listening | score %u%% | warmup %u/100",(unsigned)(readStat(published.score)*100/255),(unsigned)readStat(published.warmup));
   char line[256];snprintf(line,sizeof(line),"%s\nFrames: %lu  Detections: %lu\nMax frame: %lu us  Dropped: %lu",headline,
     (unsigned long)readStat(published.frames),(unsigned long)readStat(published.detections),
     (unsigned long)readStat(published.maxFrameUs),(unsigned long)readStat(published.dropped));
   lv_obj_set_size(label,a->render_width,a->render_height);lv_obj_set_style_text_align(label,LV_TEXT_ALIGN_CENTER,0);lv_label_set_text(label,line);a->exchange_call(TACTULA_X_RENDER_DONE);
 }else if(a->event==TACTULA_NATIVE_STOP){stop(a,"Voice Assist unloaded");}
}
