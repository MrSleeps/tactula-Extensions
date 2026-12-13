export async function mount({root,api,menu,isActive}){
const $=id=>root.querySelector("#"+id);
  const printerText = (value, max = 40) => {
    if (typeof value !== "string" && typeof value !== "number") return "";
    const text = String(value).trim();
    if (!text || text.length > max ||
        /[{}[\]\\\\]/.test(text)) return "";
    return text;
  };
  function renderPrinterAms(units) {
    const target = $("modPrAms");
    target.replaceChildren();
    if (!Array.isArray(units) || !units.length) {
      target.textContent = "No AMS data yet";
      return;
    }
    for (const unit of units.slice(0, 6)) {
      if (!unit || typeof unit !== "object") continue;
      const card = document.createElement("div");
      card.className = "pr-ams-unit";
      const title = document.createElement("strong");
      const humidity = Number(unit.humidity);
      title.textContent = "AMS " + (printerText(unit.unit, 3) || "—") +
        " · humidity " + (Number.isFinite(humidity) && humidity >= 0 && humidity <= 100
            ? humidity + "%" : "—");
      card.appendChild(title);
      for (const tray of (Array.isArray(unit.slots) ? unit.slots.slice(0, 4) : [])) {
        if (!tray || typeof tray !== "object") continue;
        const line = document.createElement("div");
        line.className = "pr-ams-slot";
        const dot = document.createElement("span");
        dot.className = "pr-ams-dot";
        dot.style.background = /^#[0-9a-fA-F]{6}$/.test(tray.colour || "")
          ? tray.colour : "#444963";
        const label = document.createElement("span");
        const material = tray.present ? printerText(tray.type, 32) || "Loaded" : "Empty";
        label.textContent = "Slot " + (printerText(tray.slot, 2) || "?") + ": " + material;
        line.append(dot, label);
        card.appendChild(line);
      }
      target.appendChild(card);
    }
  }


const sel=$("modPrDevice");let stopped=false,busy=false,timer;
function message(s){$("modPrMessage").textContent=s;}
async function discover(){
 const result=await api.options();const old=sel.value;sel.replaceChildren();
 for(const o of result.options||[]){const el=document.createElement("option");el.value=o.value;el.textContent=o.label;sel.append(el);}
 for(const serial of Object.keys(menu.values||{})){if(serial!=="_"&&![...sel.options].some(o=>o.value===serial)){const el=document.createElement("option");el.value=serial;el.textContent=menu.values[serial]?.display_name||serial;sel.append(el);}}
 if([...sel.options].some(o=>o.value===old))sel.value=old;
 if(!sel.options.length)message("No printers found. Switch on the printer and refresh discovery.");
}
function config(){
 const v=menu.values?.[sel.value]||{};
 $("modPrEnabled").checked=(v.enabled??"1")==="1";
 $("modPrSource").value="ha";$("modPrSerial").value=sel.value;
 $("modPrDisplayName").value=v.display_name||"";
 $("modPrCamera").value=v.camera||"";$("modPrCameraRefresh").value=v.camera_refresh||"60";
}
async function refresh(){
 if(stopped||busy||!isActive()||!sel.value)return;busy=true;const scope=sel.value;
 try{
 const rows=await api.status(scope);if(stopped||scope!==sel.value)return;
 const by=k=>rows.find(r=>r.key===k);const val=k=>by(k)?.value||"—";
 $("modPrState").textContent=val("connection");$("modPrJob").textContent=val("job");
 $("modPrProgress").value=Math.max(0,by("job")?.progress||0);
 for(const [id,key] of [["Pct","progress"],["Time","remaining"],["Layer","layers"],["Nozzle","nozzle"],["Bed","bed"],["Chamber","chamber"]])$("modPr"+id).textContent=val(key).replace(/ C/g,"°C");
 $("modPrLightOn").disabled=$("modPrLightOff").disabled=val("connection")!=="Online";
 const units=[];for(const r of rows){const m=/^ams_(\d+)(?:_(\d+))?$/.exec(r.key);if(!m)continue;const n=Number(m[1]);let u=units.find(u=>u.unit===n+1);if(!u){u={unit:n+1,slots:[]};units.push(u);}if(m[2]===undefined){const h=/([0-9]+)%/.exec(r.value);u.humidity=h?Number(h[1]):undefined;}else u.slots.push({slot:Number(m[2])+1,present:r.value!=="Empty",type:r.value,colour:r.detail});}
 renderPrinterAms(units);$("modPrFault").textContent=rows.filter(r=>r.kind==="alert").map(r=>r.label+": "+r.value).join(" · ");
 }catch(e){$("modPrFault").textContent=e.message;}finally{busy=false;}
}
sel.addEventListener("change",()=>{config();refresh();});
$("modPrDiscover").onclick=async()=>{try{await discover();config();await refresh();}catch(e){message(e.message);}};
$("modPrConfig").onsubmit=async e=>{e.preventDefault();const scope=sel.value;if(!scope)return;const values={enabled:$("modPrEnabled").checked?"1":"0",display_name:$("modPrDisplayName").value,camera:$("modPrCamera").value,camera_refresh:$("modPrCameraRefresh").value};try{await api.save(scope,values);menu.values??={};menu.values[scope]={...menu.values[scope],...values};message("Printer settings saved");await refresh();}catch(e){message(e.message);}};
for(const [id,action] of [["modPrLightOn","light_on"],["modPrLightOff","light_off"]])$(id).onclick=async()=>{try{await api.action(sel.value,action);await refresh();}catch(e){message(e.message);}};
try{await discover();config();await refresh();}catch(e){message(e.message);}
if(api.entities){try{const data=await api.entities();const list=$("modPrCameraList");for(const entity of Array.isArray(data)?data:(data.entities||[])){const id=entity.id||entity.entity_id;if(typeof id!=="string"||!id.startsWith("camera."))continue;const option=document.createElement("option");option.value=id;option.label=entity.name||id;list.append(option);}}catch(e){/* manual entity input remains available */}}
timer=setInterval(refresh,4000);return ()=>{stopped=true;clearInterval(timer);};
}
