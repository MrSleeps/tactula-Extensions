#!/usr/bin/env python3
"""Build Climate with the selected firmware's LVGL headers and compiler."""
import argparse, json, pathlib, shlex, subprocess, re
p=argparse.ArgumentParser()
p.add_argument("--firmware",type=pathlib.Path,required=True)
a=p.parse_args()
root=pathlib.Path(__file__).resolve().parents[1]
fw=a.firmware.resolve()
# The module ABI header alone does not prove that the host implements these operations.
host_sdk=(fw/"include/tactula_module_sdk.h").read_text()
if not all(re.search(r"\b"+name+r"\s*=",host_sdk) for name in ("TACTULA_X_SETTING_ENTITY","TACTULA_X_HA_STATE","TACTULA_X_BIND_ARC","TACTULA_X_ARC_DRAG","TACTULA_X_DETAIL_REGISTER","TACTULA_X_DETAIL_CONTEXT","TACTULA_X_HA_SERVICE_DEFERRED","TACTULA_X_HA_SERVICE_SUPERSEDE","TACTULA_X_HA_SERVICE_REFRESH")):
    raise SystemExit("Climate requires the HA entity-selection, arc interaction and detail popup SDK; use experiment/s3-ttf-memory or a later compatible firmware branch (TACTULA_MODULE_FIRMWARE_BRANCH).")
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
obj=out/"climate.o"
elf=out/"native-climate.elf"
subprocess.run(cmd+["-Os","-fPIC","-fno-lto","-fno-exceptions","-fno-rtti","-fno-stack-protector","-fvisibility=hidden","-ffunction-sections","-fdata-sections","-fno-merge-constants",*(["-mno-text-section-literals"] if "xtensa" in compiler else ["-mno-relax"]),"-fno-jump-tables","-fno-tree-switch-conversion","-c",str(root/"modules/climate/climate.cpp"),"-o",str(obj)],cwd=cwd,check=True)
subprocess.run([compiler,"-nostdlib","-nostartfiles","-shared","-Wl,-e,app_main","-Wl,--gc-sections",str(obj),"-o",str(elf)],check=True)
prefix=compiler.rsplit("-",1)[0]
imports=subprocess.check_output([prefix+"-nm","-D","-u",str(elf)],text=True)
exports=set(re.findall(r'\{"([^"]+)",\s*reinterpret_cast', (fw/"src/deck_native_runtime.cpp").read_text()))
missing={line.split()[-1] for line in imports.splitlines() if line.strip()}-exports
if missing: raise RuntimeError("Missing runtime exports: "+", ".join(sorted(missing)))
subprocess.run([prefix+"-strip","--strip-unneeded","--remove-section=.comment","--remove-section=.dynamic","--remove-section=.xt.lit","--remove-section=.xt.prop","--remove-section=.xtensa.info",str(elf)],check=True)
print("Built",elf)
