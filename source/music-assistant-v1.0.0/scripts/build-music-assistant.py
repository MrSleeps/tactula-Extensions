#!/usr/bin/env python3
"""Build Music Assistant with the selected firmware's LVGL headers and compiler."""
import argparse, json, pathlib, shlex, subprocess, re
p=argparse.ArgumentParser()
p.add_argument("--firmware",type=pathlib.Path,required=True)
a=p.parse_args()
root=pathlib.Path(__file__).resolve().parents[1]
fw=a.firmware.resolve()
# The module ABI header alone does not prove that the host implements these operations.
host_sdk=(fw/"include/tactula_module_sdk.h").read_text()
if not all(re.search(r"\b"+name+r"\s*=",host_sdk) for name in ("TACTULA_X_SETTING_ENTITY","TACTULA_X_HA_STATE","TACTULA_X_HA_MEDIA_ATTRIBUTE","TACTULA_X_HA_SERVICE","TACTULA_X_FIELD","TACTULA_X_FIELD_READ","TACTULA_X_ENTITY_POLICY")):
    raise SystemExit("Music Assistant requires the V3 entity, settings and HA service SDK.")
db=json.loads((fw/"compile_commands.json").read_text())
item=next(i for i in db if pathlib.Path(i["file"]).name=="deck_ui_fit.cpp")
cwd=pathlib.Path(item["directory"])
old=(cwd/item["file"]).resolve()
args=item.get("arguments") or shlex.split(item["command"])
compiler=args[0]
cmd=[compiler,"-I"+str(root/"sdk/include")]
skip=False
for tok in args[1:]:
    if skip:
        skip=False
        continue
    if tok in ("-o","-MF","-MT","-MQ"):
        skip=True
        continue
    if tok in ("-c","-MMD","-MD","-MP","-fno-pic","-fno-PIC","-fno-pie","-fno-PIE") or tok.startswith(("-flto","-MF","-MT","-MQ")):
        continue
    if not tok.startswith("-") and (cwd/tok).resolve()==old:
        continue
    cmd.append(tok)
out=root/"build"
out.mkdir(exist_ok=True)
obj=out/"music-assistant.o"
elf=out/"native-music-assistant.elf"
player=out/"music-assistant-player.o"
flags=["-Os","-fPIC","-fno-lto","-fno-exceptions","-fno-rtti","-fno-stack-protector","-fvisibility=hidden","-ffunction-sections","-fdata-sections","-fno-merge-constants",*(["-mno-text-section-literals"] if "xtensa" in compiler else ["-mno-relax"]),"-fno-jump-tables","-fno-tree-switch-conversion"]
library=all(re.search(r"\b"+name+r"\s*=",host_sdk) for name in ("TACTULA_X_HA_MUSIC_REQUEST","TACTULA_X_HA_MUSIC_ROW","TACTULA_X_HA_MUSIC_PLAYER"))
exports=set(re.findall(r'\{"([^"]+)",\s*reinterpret_cast', (fw/"src/deck_native_runtime.cpp").read_text()))
scroll=library and {"lv_obj_get_style_prop","lv_obj_get_coords","lv_obj_get_scroll_y","lv_obj_get_scroll_bottom","lv_obj_update_layout","tactula_log"}.issubset(exports)
subprocess.run(cmd+flags+["-DTACTULA_MUSIC_LIBRARY_SDK="+str(int(library)),"-DTACTULA_MUSIC_SCROLL_SDK="+str(int(scroll)),"-c",str(root/"modules/music-assistant/music-assistant.cpp"),"-o",str(obj)],cwd=cwd,check=True)
detail=library and bool(re.search(r"\bTACTULA_X_DETAIL_OPEN\s*=",host_sdk))
subprocess.run(cmd+flags+["-DTACTULA_MA_REUSE=1","-DTACTULA_MUSIC_DETAIL_SDK="+str(int(detail)),"-c",str(root/"modules/media-player/media-player.cpp"),"-o",str(player)],cwd=cwd,check=True)
subprocess.run([compiler,"-nostdlib","-nostartfiles","-shared","-Wl,-e,app_main","-Wl,--gc-sections",str(obj),str(player),"-o",str(elf)],check=True)
print("Music library SDK:", "enabled" if library else "not present; player and presets only")
print("Music scroll SDK:", "enabled" if scroll else "not present; legacy scroll rendering")
print("Music popup SDK:", "enabled" if detail else "not present; no Browse music button")
prefix=compiler.rsplit("-",1)[0]
imports=subprocess.check_output([prefix+"-nm","-D","-u",str(elf)],text=True)
missing={line.split()[-1] for line in imports.splitlines() if line.strip()}-exports
if missing: raise RuntimeError("Missing runtime exports: "+", ".join(sorted(missing)))
subprocess.run([prefix+"-strip","--strip-unneeded","--remove-section=.comment","--remove-section=.dynamic","--remove-section=.xt.lit","--remove-section=.xt.prop","--remove-section=.xtensa.info",str(elf)],check=True)
print("Built",elf)
