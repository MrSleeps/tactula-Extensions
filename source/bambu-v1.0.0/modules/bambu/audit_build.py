#!/usr/bin/env python3
"""Compile the actual Bambu sources as PIC objects, and inventory host imports.

The HA renderer target is a development test candidate. It does not resolve host C++
symbols or allow a firmware build to conceal the port's dependencies.
"""
import argparse
import json
import pathlib
import shlex
import subprocess
import sys
import os
import shutil
import re

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
SOURCES = ["deck_bambu.cpp", "deck_bambu_ha.cpp", "deck_hms.cpp",
           "deck_office_bambu.cpp", "deck_ui_bambu.cpp"]
def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--firmware", type=pathlib.Path, default=ROOT.parent / "ESP32-Touchscreen-bedroom")
    parser.add_argument("--database", type=pathlib.Path)
    parser.add_argument("--ha-elf", action="store_true", help="Link the original HA backend as a development ELF for ABI inspection")
    parser.add_argument("--architecture", choices=("esp32s3","esp32p4"), default="esp32s3")
    args = parser.parse_args()
    firmware = args.firmware.resolve()
    database = json.loads((args.database or firmware / "compile_commands.json").read_text())
    p4 = args.architecture == "esp32p4"
    if p4 and not args.ha_elf:
        sys.exit("P4 supports the native HA extension; direct LAN audit remains S3-only.")
    def tokens(item):
        return item.get("arguments") or shlex.split(item["command"])
    def target_command(item):
        source = (pathlib.Path(item["directory"]) / item["file"]).resolve()
        t = tokens(item)
        return source.parent == firmware / "src" and source.suffix == ".cpp" and (
            any("BOARD_IS_WAVESHARE_7B=1" in x for x in t) if p4 else "xtensa" in t[0])
    matches = [i for i in database if target_command(i)]
    if p4 and not matches:
        pio = os.environ.get("TACTULA_PROBE_PIO", "pio")
        target = "waveshare_esp32p4_7b_tactula"
        subprocess.run([pio, "run", "-e", target], cwd=firmware, check=True)
        subprocess.run([pio, "run", "-e", target, "-t", "compiledb"], cwd=firmware, check=True)
        database = json.loads((args.database or firmware / "compile_commands.json").read_text())
        matches = [i for i in database if target_command(i)]
    commands = {pathlib.Path(i["file"]).name: i for i in matches}
    if p4:
        # The Waveshare firmware intentionally excludes the built-in Bambu
        # sources. Use an actual application command for module-owned copies.
        template = next((commands[k] for k in ("deck_ui_fit.cpp","deck_native.cpp","agent.cpp") if k in commands),None)
        if template is None:
            sys.exit("No Waveshare application compile command found")
    else:
        missing = set(SOURCES) - commands.keys()
        if missing and not args.ha_elf:
            sys.exit("Missing Bambu commands: " + ", ".join(sorted(missing)) +
                     ". Generate the database with PlatformIO env:with_bambu.")
        # Standard S3 module builds intentionally exclude firmware Bambu.
        template = next((commands[k] for k in ("deck_bambu_ha.cpp","deck_ui_fit.cpp","deck_native.cpp") if k in commands),None)
        if template is None:
            sys.exit("No S3 application compile command found")
    def resolve_compiler(name):
        path = pathlib.Path(name)
        if path.is_absolute() and path.is_file():
            return str(path)
        found = shutil.which(name)
        if found:
            return found
        core = pathlib.Path(os.environ.get("PLATFORMIO_CORE_DIR",str(pathlib.Path.home()/".platformio-pioarduino")))
        candidates = sorted((core/"packages").glob("*/bin/"+path.name))
        if len(candidates)!=1:
            sys.exit("Cannot uniquely locate target compiler: "+name+" "+str(candidates))
        return str(candidates[0])
    output = ROOT / "build" / "bambu-audit"
    output.mkdir(parents=True, exist_ok=True)
    objects = []
    compiler = None
    selected = ["deck_bambu_ha.cpp", "deck_hms.cpp", "native_v2_renderer.cpp"] if args.ha_elf else SOURCES
    if args.ha_elf:
        # GCC requires a hidden DSO identity when omitting crtbegin.
        dso = output / "module_dso.cpp"
        dso.write_text('extern "C" { __attribute__((visibility("hidden"), used)) void* __dso_handle = &__dso_handle; }\n')
    for name in selected + ["module_entry.cpp"] + (["module_dso.cpp"] if args.ha_elf else []):
        item = commands.get(name, template)
        directory = pathlib.Path(item["directory"])
        old_source = (directory / item["file"]).resolve()
        original = item.get("arguments") or shlex.split(item["command"])
        # Keep framework include paths and compile definitions, but do not
        # write any objects or dependency files into the firmware build.
        cmd = [resolve_compiler(original[0]), "-I" + str(ROOT / "sdk" / "include"), "-I" + str(HERE / "src")]
        skip = False
        for token in original[1:]:
            if skip:
                skip = False
                continue
            if token in ("-o", "-MF", "-MT", "-MQ"):
                skip = True
                continue
            if token in ("-c", "-MMD", "-MD", "-MP", "-fno-pic", "-fno-PIC", "-fno-pie", "-fno-PIE") or token.startswith(("-flto", "-MF", "-MT", "-MQ")):
                continue
            if not token.startswith("-") and (directory / token).resolve() == old_source:
                continue
            cmd.append(token)
        source = dso if name == "module_dso.cpp" else HERE / "src" / name
        obj = output / (name + ".o")
        if args.ha_elf:
            cmd += ["-DTACTULA_BAMBU_NATIVE=1", "-Os", "-fvisibility=hidden", "-fno-exceptions", "-fno-rtti", "-fno-stack-protector", "-ffunction-sections", "-fdata-sections", "-fno-merge-constants", "-fno-tree-switch-conversion"] + (["-mno-relax"] if p4 else ["-mno-text-section-literals"])
        cmd += ["-fPIC", "-fno-lto", "-fno-jump-tables", "-I" + str(firmware / "src"), "-I" + str(firmware / "include"),
                "-c", str(source), "-o", str(obj)]
        print("Compiling independent PIC object:", name, flush=True)
        subprocess.run(cmd, cwd=directory, check=True)
        objects.append(str(obj))
        if compiler is None:
            compiler = cmd[0]
    if args.ha_elf:
        # Retain the actual backend and HMS implementation, but not LAN/UI
        # dependencies. Do not strip diagnostics or advertise this as runnable.
        elf = output / "bambu-ha-development.elf"
        subprocess.run([compiler, "-nostdlib", "-nostartfiles", "-shared", "-Wl,-e,app_main", "-Wl,--gc-sections", *(["-Wl,--no-relax"] if p4 else []), *objects, "-o", str(elf)], check=True)
        prefix = compiler.rsplit("-", 1)[0]
        raw = subprocess.check_output([prefix+"-nm", "-D", "-u", str(elf)], text=True)
        human = subprocess.check_output([prefix+"-nm", "-D", "-u", "-C", str(elf)], text=True)
        (output / "imports.raw.txt").write_text(raw)
        (output / "imports.txt").write_text(human)
        with (output / "layout.txt").open("w") as report:
            subprocess.run([prefix+"-readelf", "-W", "-S", "-r", "-s", str(elf)], stdout=report, check=True)
        # Keep lifecycle arrays and the full diagnostic ELF. Validate every
        # dynamic import against the selected firmware before packaging.
        imports = {line.split()[-1] for line in raw.splitlines() if line.strip()}
        exports = set(re.findall(r'\{"([^"]+)",\s*reinterpret_cast', (firmware/"src"/"deck_native_runtime.cpp").read_text()))
        missing = sorted(imports - exports)
        if missing:
            sys.exit("Missing firmware runtime exports: " + ", ".join(missing))
        # Produce a separate stripped candidate for size inspection; keep the full diagnostic ELF.
        candidate = output / "bambu-ha-stripped.elf"
        import shutil
        shutil.copyfile(elf, candidate)
        subprocess.run([prefix+"-strip","--strip-unneeded","--remove-section=.comment","--remove-section=.dynamic","--remove-section=.xt.lit","--remove-section=.xt.prop","--remove-section=.xtensa.info",str(candidate)],check=True)
        print("Bambu HA stripped candidate size:", candidate.stat().st_size, flush=True)
        print("Bambu HA ELF size:", elf.stat().st_size, flush=True)
        print("Unresolved dynamic imports:", len(raw.splitlines()), flush=True)
        print(human, flush=True)
        print("Development ELF only: HA bridge and runtime require hardware validation. Do not upload this diagnostic ELF.", flush=True)
        return
    # Partial link resolves dependencies between copied sources but retains
    # external imports. It is ET_REL, not an uploadable module.
    combined = output / "bambu-port.o"
    subprocess.run([compiler, "-nostdlib", "-r", "-o", str(combined), *objects], check=True)
    compiler_path = pathlib.Path(compiler)
    nm = str(compiler_path.with_name(compiler_path.name.rsplit("-",1)[0]+"-nm"))
    raw = subprocess.check_output([nm, "-u", str(combined)], text=True)
    human = subprocess.check_output([nm, "-u", "-C", str(combined)], text=True)
    (output / "imports.raw.txt").write_text(raw)
    (output / "imports.txt").write_text(human)
    print("Unresolved imports:", len(raw.splitlines()))
    print("Report:", output / "imports.txt")
    print("This is a compile/import audit only; no runtime-ready ELF was generated.")
if __name__ == "__main__":
    main()
