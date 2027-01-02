#!/usr/bin/env python3
"""Copy to scripts/build-hello-tactula.py in your module workspace."""
import argparse, json, pathlib, shlex, subprocess, re
p=argparse.ArgumentParser()
p.add_argument("--firmware",type=pathlib.Path,required=True)
a=p.parse_args()
root=pathlib.Path(__file__).resolve().parents[1]
fw=a.firmware.resolve()
db=json.loads((fw/"compile_commands.json").read_text())
item=next((i for i in db if pathlib.Path(i["file"]).name=="deck_ui_fit.cpp"),None)
if item is None:
    item=next((i for i in db if pathlib.Path(i["file"]).name=="deck_native.cpp"),None)
if item is None:
    raise SystemExit("No matching firmware C++ compiler entry in compile_commands.json")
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
obj=out/"hello-tactula.o"
elf=out/"native-hello-tactula.elf"
subprocess.run(cmd+["-Os","-fPIC","-fno-lto","-fno-exceptions","-fno-rtti","-fno-stack-protector","-fvisibility=hidden","-ffunction-sections","-fdata-sections","-fno-merge-constants",*(["-mno-text-section-literals"] if "xtensa" in compiler else ["-mno-relax"]),"-fno-jump-tables","-fno-tree-switch-conversion","-c",str(root/"modules/hello-tactula/hello.cpp"),"-o",str(obj)],cwd=cwd,check=True)
subprocess.run([compiler,"-nostdlib","-nostartfiles","-shared","-Wl,-e,app_main","-Wl,--gc-sections",str(obj),"-o",str(elf)],check=True)
prefix=compiler.rsplit("-",1)[0]
imports=subprocess.check_output([prefix+"-nm","-D","-u",str(elf)],text=True)
exports=set(re.findall(r'\{"([^"]+)",\s*reinterpret_cast', (fw/"src/deck_native_runtime.cpp").read_text()))
missing={line.split()[-1] for line in imports.splitlines() if line.strip()}-exports
if missing: raise RuntimeError("Missing runtime exports: "+", ".join(sorted(missing)))
subprocess.run([prefix+"-strip","--strip-unneeded","--remove-section=.comment","--remove-section=.dynamic","--remove-section=.xt.lit","--remove-section=.xt.prop","--remove-section=.xtensa.info",str(elf)],check=True)
print("Built",elf)
