export async function mount({root,isActive,api}){
  const $=id=>root.querySelector("#"+id);
  let disposed=false,poll=null,epoch=0,busy=false,request=false,uploading=false,synced=false,selected=null,soundsLoaded=false;
  let local=[],shared=[],polls=0,voiceControls=false,remoteSpeaker=true,remoteMic=true,remoteMode=null;
  let micInput=null,micBusy=false,micDirty=false;
  const active=()=>!disposed&&isActive();
  const micFields=["micPga","micBoost","micSource"];
  function micDisplay(){ $("micBoostValue").textContent=$("micBoost").value+" dB"; }
  function micControls(){for(const id of [...micFields,"micApply","micDefaults"])$(id).disabled=!micInput||micBusy;}
  function micSync(v){const old=micInput;micInput=v||null;$("voiceMicInput").classList.toggle("hidden",!micInput||!voiceControls);if(micInput&&(!micDirty||!old)){ $("micPga").value=String(v.pga);$("micBoost").value=String(v.boost_db);$("micSource").value=String(v.source);micDisplay();}micControls();}
  for(const id of micFields)$(id).oninput=()=>{micDirty=true;micDisplay();};
  $("micDefaults").onclick=()=>{micDirty=true;$("micPga").value="12";$("micBoost").value="6";$("micSource").value="0";micDisplay();};
  $("micApply").onclick=async()=>{if(!micInput||micBusy)return;micBusy=true;micControls();$("micInputStatus").textContent="Saving microphone settings…";try{await post("/api/agent",new URLSearchParams({action:"mic-input",pga:$("micPga").value,boost_db:$("micBoost").value,source:$("micSource").value}));micDirty=false;$("micInputStatus").textContent="Microphone settings saved.";}catch(e){$("micInputStatus").textContent=e.message;}finally{micBusy=false;micControls();await refreshAssist();}};
  const message=(text,error=false)=>{$("voiceMessage").textContent=text;$("voiceMessage").classList.toggle("voice-error",error);};
  const get=async(url,options={})=>{
    const r=await fetch(url,{cache:"no-store",...options});let d={};try{d=await r.json();}catch(e){}
    if(!r.ok||d.success===false)throw Error(d.message||d.error||"Request failed: "+r.status);return d;
  };
  const post=(url,params)=>get(url,{method:"POST",body:params});
  function controls(){
    const locked=busy||request||uploading;
    for(const id of ["wakeBrowse","wakeModel","wakeClear"])$(id).disabled=locked;
    $("wakeUpload").disabled=locked||!selected;
    for(const id of ["wakeWindow","wakeStep","wakeArena"])$(id).disabled=locked||!synced;
    for(const id of ["wakeCutoff","wakeCutoffReset"])$(id).disabled=request||uploading||!synced;
    $("wakeEnabled").disabled=!synced||request||uploading;
    const external=voiceControls&&!$("voiceInternalSpeaker").checked;
    if(external)$("voiceConversationMode").value="one-shot";
    $("voiceConversationMode").disabled=!synced||request||external;
    for(const id of ["voiceInternalSpeaker","voiceMicrophone"])$(id).disabled=!voiceControls||!synced||request||uploading;
    $("assistStart").disabled=voiceControls&&!remoteMic;
    $("assistTest").disabled=voiceControls&&!remoteMic;
    for(const id of ["voiceWakeSound","voiceEndSound"])$(id).disabled=!soundsLoaded||request;
    $("voiceSave").disabled=!synced||!soundsLoaded||request||uploading;
  }
  function updateCutoff(){ $("wakeCutoffValue").textContent=$("wakeCutoff").value+"%"; }
  $("voiceInternalSpeaker").onchange=controls;
  $("wakeCutoff").oninput=updateCutoff;
  $("wakeCutoffReset").onclick=()=>{$("wakeCutoff").value="50";updateCutoff();};
  function fillSounds(values=[$("voiceWakeSound").value,$("voiceEndSound").value]){
    ["voiceWakeSound","voiceEndSound"].forEach((id,index)=>{
      const sel=$(id),value=values[index]||(index?"beep":"bell");
      sel.replaceChildren(new Option("Bell chime","bell"),new Option("Electronic beep","beep"),new Option("Silent","silent"));
      const group=document.createElement("optgroup");group.label="Local sound library";
      for(const f of local.filter(f=>!f.error&&f.ms<=2000))group.append(new Option(f.name,f.name));
      if(group.children.length)sel.append(group);
      const companion=document.createElement("optgroup");companion.label="Companion sound library";
      const prefix="media-source://media_source/local/tactula-sounds/";
      for(const f of shared.filter(f=>f.duration_ms>0&&f.duration_ms<=2000&&typeof f.url==="string"&&f.url.startsWith(prefix)))
        companion.append(new Option(f.name+" ("+(f.duration_ms/1000).toFixed(2)+" s)","companion:"+f.url.slice(prefix.length)));
      if(companion.children.length)sel.append(companion);
      if(!Array.from(sel.options).some(o=>o.value===value))sel.add(new Option(value+" (saved / unavailable)",value));
      sel.value=value;
    });
  }
  async function loadLocal(){
    const d=await get("/api/audio");local=d.files||[];if(Array.isArray(d.companion)&&!shared.length)shared=d.companion;
    fillSounds();
  }
  async function loadCompanion(refresh=false){
    $("voiceCompanionRefresh").disabled=true;
    try{
      if(refresh)await post("/api/companion/sounds/refresh",new URLSearchParams());
      const next=[];
      for(let page=0;page<9;++page){
        const d=await get("/api/companion/sounds?page="+page);
        if(d.version!==1||d.page!==page||!Array.isArray(d.sounds))throw Error("Invalid Companion catalogue");
        next.push(...d.sounds);if(!d.more)break;
      }
      if(disposed)return;shared=next;fillSounds();
      $("voiceCompanionStatus").textContent="Shared cues up to 2 seconds are available.";
    }catch(e){if(!disposed)$("voiceCompanionStatus").textContent="Companion catalogue: "+e.message;}
    finally{$("voiceCompanionRefresh").disabled=false;}
  }
  async function refreshAssist(){
    clearTimeout(poll);const generation=++epoch;
    if(!active())return;
    try{
      const d=await get("/api/agent");
      if(disposed||generation!==epoch)return;
      if(!d.voice_module||!d.wake)throw Error("Voice Assist is not running");
      const w=d.wake;busy=!!w.busy;
      voiceControls=!!d.voice_controls;
      if(!micBusy)micSync(d.mic_input);
      $("voiceMqttControls").classList.toggle("hidden",!voiceControls);
      if(voiceControls){
        const speaker=d.internal_speaker!==false,mic=d.microphone_enabled!==false;
        // Preserve unsaved local edits, but reflect changes from HA immediately.
        if(!synced||speaker!==remoteSpeaker)$("voiceInternalSpeaker").checked=speaker;
        if(!synced||mic!==remoteMic)$("voiceMicrophone").checked=mic;
        remoteSpeaker=speaker;remoteMic=mic;
      }
      const mode=d.conversation_mode==="continuous"?"continuous":"one-shot";
      if(!synced||mode!==remoteMode)$("voiceConversationMode").value=mode;
      remoteMode=mode;
      $("assistStatus").textContent=d.state+(voiceControls&&!remoteMic?" · Microphone off":" · mic "+Number(d.level).toFixed(1)+" dBFS")+(d.error?" · "+d.error:"");
      $("wakeChannelDiagnostics").textContent=d.mic_diagnostics && d.mic_diagnostics.valid ? "Mic 1 "+Number(d.mic_diagnostics.mic1_dbfs).toFixed(1)+" dBFS · Mic 2 "+Number(d.mic_diagnostics.mic2_dbfs).toFixed(1)+" dBFS · Input clipping "+d.mic_diagnostics.input_clips+" / "+d.mic_diagnostics.samples+" samples (both channels)" : "";
      $("assistCommand").textContent=d.user||"";$("assistReply").textContent=d.reply||"";
      $("assistCommandRow").classList.toggle("hidden",!d.user);$("assistReplyRow").classList.toggle("hidden",!d.reply);
      $("assistTranscript").classList.toggle("hidden",!d.user&&!d.reply);
      if(d.chimes)$("voiceSoundDiagnostics").textContent="Active: "+d.chimes.wake+" / "+d.chimes.end+" · Last wake: "+d.chimes.last_wake+" · Last end: "+d.chimes.last_end;
      $("wakeStatus").textContent=(voiceControls&&!remoteMic?"Microphone off":w.enabled?(w.listening?"Listening locally":"Waiting for microphone"):w.busy?"Stopping":"Disabled")+(w.saved_enabled?" · Wake word enabled when microphone is on":" · Wake word disabled on reboot");
      if(!synced){
        $("wakeEnabled").checked=!!w.saved_enabled;$("voiceConversationMode").value=d.conversation_mode==="continuous"?"continuous":"one-shot";
        for(const [id,key] of [["wakeCutoff","cutoff"],["wakeWindow","window"],["wakeStep","step"],["wakeArena","arena"]])$(id).value=w[key];
        updateCutoff();
        if(d.chimes){fillSounds([d.chimes.wake,d.chimes.end]);soundsLoaded=true;}
        synced=true;
      }
      controls();
      // Read the module's own inference counters; the compatibility status
      // endpoint contains only host microphone/transport statistics.
      if(++polls%3===1&&!request&&!uploading){
        try{
          const rows=await api.status("");if(disposed||generation!==epoch)return;
          const v=Object.fromEntries(rows.map(r=>[r.key,r.value]));
          const live=!!w.listening&&(!voiceControls||remoteMic)&&Number(v.recent_samples)>0;
          const peak=Number(v.recent_pcm_peak),samples=Number(v.recent_samples),clips=Number(v.recent_clipped);
          $("wakeRecentMeter").value=live?Number(v.recent_score)||0:0;
          $("wakeRecentValue").textContent=live?(v.recent_score||0)+"% / "+w.cutoff+"% threshold":"—";
          $("wakeSignalDiagnostics").textContent=live?"Raw peak "+v.recent_raw+"% · PCM peak "+(peak>0?(20*Math.log10(peak/32768)).toFixed(1):"−96")+" dBFS · Clipped "+clips+" / "+samples+" samples · Noise floor "+Number(d.floor).toFixed(1)+" dBFS":"Waiting for live wake-word audio…";
          $("wakeDiagnostics").textContent="Score "+(v.score||0)+"% · peak "+(v.peak||0)+"% · threshold "+w.cutoff+"% · frames "+(v.frames||0)+" · inferences "+(v.inferences||0)+" · detections "+(v.detections||0)+" · warm-up "+(v.warmup||0)+"/100 · max inference "+(v.max_inference_us||0)+" µs · dropped "+(v.dropped||0);
        }catch(e){if(!disposed){$("wakeDiagnostics").textContent="Inference diagnostics unavailable";$("wakeRecentMeter").value=0;$("wakeRecentValue").textContent="—";$("wakeSignalDiagnostics").textContent="Live diagnostics unavailable";}}
      }
    }catch(e){if(!disposed&&generation===epoch){$("assistStatus").textContent=e.message;$("wakeStatus").textContent=e.message;}}
    finally{if(active()&&generation===epoch)poll=setTimeout(refreshAssist,1000);}
  }
  async function action(action){try{await post("/api/agent",new URLSearchParams({action}));await refreshAssist();}catch(e){message(e.message,true);}}
  $("assistStart").onclick=()=>action("start");$("assistStop").onclick=()=>action("stop");$("assistTest").onclick=()=>action("test");
  function selectFile(file){
    if(!file||!file.name.toLowerCase().endsWith(".tflite")||file.size<8||file.size>262144){message("Choose a TFLite model up to 256 KiB.",true);return;}
    selected=file;$("wakeFileName").textContent=file.name;$("wakeFileInfo").textContent=(file.size/1024).toFixed(1)+" KiB";
    $("wakeSelected").classList.remove("hidden");$("wakeUploadStatus").textContent="Ready to upload";controls();
  }
  function clearFile(){selected=null;$("wakeModel").value="";$("wakeSelected").classList.add("hidden");controls();}
  $("wakeBrowse").onclick=()=>$("wakeModel").click();
  $("wakeModel").onchange=e=>{if(!busy&&!request&&!uploading)selectFile(e.target.files[0]);e.target.value="";};
  $("wakeClear").onclick=()=>{clearFile();$("wakeUploadStatus").textContent="";};
  const drop=$("wakeDrop");
  for(const event of ["dragenter","dragover"])drop.addEventListener(event,e=>{e.preventDefault();if(!busy&&!request&&!uploading)drop.classList.add("drag");});
  drop.addEventListener("dragleave",e=>{if(!drop.contains(e.relatedTarget))drop.classList.remove("drag");});
  drop.addEventListener("drop",e=>{e.preventDefault();drop.classList.remove("drag");if(!busy&&!request&&!uploading&&e.dataTransfer.files.length===1)selectFile(e.dataTransfer.files[0]);});
  $("wakeUpload").onclick=async()=>{
    if(!selected||busy||request||uploading)return;const file=selected,body=new FormData();body.append("file",file);
    uploading=true;controls();$("wakeUploadStatus").textContent="Uploading "+file.name+"…";
    try{await post("/api/agent/model",body);clearFile();$("wakeUploadStatus").textContent="Stored: "+file.name;message("Wake-word model stored.");}
    catch(e){$("wakeUploadStatus").textContent=e.message;message(e.message,true);}
    finally{uploading=false;controls();await refreshAssist();}
  };
  $("voiceSoundUpload").onclick=()=>$("voiceAudioFile").click();
  $("voiceAudioFile").onchange=async e=>{
    const file=e.target.files[0];e.target.value="";if(!file)return;
    const base=file.name.toLowerCase().replace(/\.wave?$/,"").replace(/[^a-z0-9._-]+/g,"-").slice(0,35);
    const name=(base||"sound")+".wav",body=new FormData();body.append("sound",file,name);
    $("voiceSoundUpload").disabled=true;
    try{await post("/api/audio/upload?n="+encodeURIComponent(name),body);await loadLocal();message("Sound stored.");}
    catch(e){message(e.message,true);}finally{$("voiceSoundUpload").disabled=false;}
  };
  $("voiceCompanionRefresh").onclick=()=>loadCompanion(true);
  $("voiceSave").onclick=async()=>{
    if(request||uploading||!synced||!soundsLoaded)return;
    const body=new URLSearchParams({voiceSettings:"1",voiceWakeEnabled:$("wakeEnabled").checked?"1":"0",
      voiceConversationMode:$("voiceConversationMode").value,voiceWakeSound:$("voiceWakeSound").value,voiceEndSound:$("voiceEndSound").value});
    if(voiceControls){body.set("voiceInternalSpeaker",$("voiceInternalSpeaker").checked?"1":"0");body.set("voiceMicrophone",$("voiceMicrophone").checked?"1":"0");}
    for(const [key,id] of [["voiceWakeCutoff","wakeCutoff"],["voiceWakeWindow","wakeWindow"],["voiceWakeStep","wakeStep"],["voiceWakeArena","wakeArena"]])body.set(key,$(id).value);
    request=true;controls();message("Saving Voice settings…");
    try{await post("/save/voice",body);synced=false;message("Voice settings saved.");}
    catch(e){message(e.message,true);}finally{request=false;controls();await refreshAssist();}
  };
  controls();
  try{await loadLocal();}catch(e){message(e.message,true);}
  await refreshAssist();
  if(active())loadCompanion();
  return ()=>{disposed=true;++epoch;clearTimeout(poll);};
}
