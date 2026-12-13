// Main-loop-only module settings policy. The host exposes a persistent blob
// and reads old NVS keys once; no host state-machine or validation is needed.
namespace {
tactula_voice_preferences savedVoicePrefs{};
bool voiceSettingsHaveRecord=false;
tactula_voice_preferences defaultVoicePrefs(){
  tactula_voice_preferences p{};
  p.size=sizeof(p);p.version=2;p.enabled=0;p.cutoff=50;p.window=5;p.step=10;p.arena=32000;p.continuous=0;
  strlcpy(p.wake_sound,"bell",sizeof(p.wake_sound));strlcpy(p.end_sound,"beep",sizeof(p.end_sound));return p;
}
bool validVoicePrefs(const tactula_voice_preferences& p){
  return p.size==sizeof(p)&&p.version==2&&p.enabled<=1&&p.continuous<=1&&
    p.cutoff>=1&&p.cutoff<=100&&p.window>=1&&p.window<=20&&p.step>=5&&p.step<=30&&p.arena>=16000&&p.arena<=131072&&
    p.wake_sound[0]&&p.end_sound[0]&&memchr(p.wake_sound,0,sizeof(p.wake_sound))&&memchr(p.end_sound,0,sizeof(p.end_sound));
}
bool builtinVoiceCue(const char* s){return !strcmp(s,"bell")||!strcmp(s,"beep")||!strcmp(s,"silent");}
int voiceSettingsControl(const tactula_voice_settings_api* api,uint32_t op,uint32_t busy,tactula_voice_preferences* prefs,char* error,size_t cap){
  if(!api||api->size<sizeof(*api)||!prefs||!error||!cap)return -1;
  auto reject=[&](const char* why){snprintf(error,cap,"%s",why);return -1;};
  // Optional capability handshake: old hosts never probe, old modules reject.
  if(op==2||op==3)return 0;
  if(op==0){
    auto p=defaultVoicePrefs();
    const int source=api->load(&p);
    const bool loaded=source>=0&&validVoicePrefs(p);
    if(!loaded){p=defaultVoicePrefs();tactula_log("Voice Assist: invalid saved settings; wake word disabled");}
    voiceSettingsHaveRecord=source==1&&loaded;
    if(source==2&&loaded){
      voiceSettingsHaveRecord=api->store(&p)==0;
      tactula_log(voiceSettingsHaveRecord?"Voice Assist: legacy settings migrated":"Voice Assist: legacy settings loaded; migration will retry on save");
    }
    savedVoicePrefs=p;*prefs=p;return 0;
  }
  if(op!=1||!validVoicePrefs(*prefs))return reject("Invalid voice settings");
  const auto& p=*prefs;const auto& old=savedVoicePrefs;
  // Cutoff-only changes are safe while listening: the module tick joins and
  // restarts its inference worker with the newly persisted settings.
  const bool modelChanged=p.window!=old.window||p.step!=old.step||p.arena!=old.arena;
  if(busy&&(modelChanged||(!old.enabled&&p.enabled)))return reject("Disable listening and wait for the microphone to stop before changing the model");
  if(strcmp(p.wake_sound,old.wake_sound)&&!builtinVoiceCue(p.wake_sound)&&api->validate_sound(p.wake_sound,error,cap)!=0)return -1;
  if(strcmp(p.end_sound,old.end_sound)&&!builtinVoiceCue(p.end_sound)&&api->validate_sound(p.end_sound,error,cap)!=0)return -1;
  if(!voiceSettingsHaveRecord||memcmp(&p,&old,sizeof(p))){
    if(api->store(&p)!=0)return reject("Voice settings could not be saved");
    savedVoicePrefs=p;voiceSettingsHaveRecord=true;
    tactula_log(p.enabled?"Voice Assist: saved listening enabled":"Voice Assist: saved listening disabled");
  }
  return 0;
}
}
