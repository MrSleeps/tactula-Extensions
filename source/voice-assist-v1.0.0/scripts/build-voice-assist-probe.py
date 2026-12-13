#!/usr/bin/env python3
"""Build an experimental P4 ELF with private TFLM and microfrontend archives."""
import argparse
import base64
import hashlib
import shutil
import struct
import json
import os
import runpy
import pathlib
import re
import shlex
import subprocess

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--firmware", type=pathlib.Path, required=True)
p.add_argument("--module", choices=["voice-assist-probe","voice-assist"], default="voice-assist-probe")
p.add_argument("--model", type=pathlib.Path)
p.add_argument("--step-ms", type=int, default=10)
p.add_argument("--archive", type=pathlib.Path, action="append", default=[],
               help="Repeat for TFLM, frontend and any private dependencies")
a = p.parse_args()
if not 5 <= a.step_ms <= 30:
    p.error("step-ms must match the model manifest and be 5..30")
root = pathlib.Path(__file__).resolve().parents[1]
fw = a.firmware.resolve()
archives = [x.resolve() for x in a.archive]
if any(not x.is_file() or x.suffix != ".a" for x in archives):
    p.error("All --archive inputs must be existing static archives")
if a.module == "voice-assist-probe":
    model = a.model.read_bytes() if a.model else runpy.run_path(str(root / "modules/voice-assist-probe/synthetic_model.py"))["make_model"]()
    if not 8 <= len(model) <= 256*1024 or model[4:8] != b"TFL3":
        p.error("Expected a bounded TFLite microWakeWord v2 model")
elif a.model:
    p.error("Voice Assist uses the model uploaded on the device")
target = "waveshare_esp32p4_7b_tactula"
pio = os.environ.get("TACTULA_PROBE_PIO", str(pathlib.Path.home() / ".venvs/platformio/bin/pio"))
db_path = fw / "compile_commands.json"
if not (fw / "src/deck_native_runtime.cpp").is_file():
    p.error("Selected firmware checkout does not contain native runtime")

def command(entry):
    return entry.get("arguments") or shlex.split(entry["command"])

# A fresh pioarduino checkout may first emit ESP-IDF's intermediate SDK
# database. Its Arduino core main.cpp also has the Waveshare board define.
# Only accept actual application sources inside this firmware checkout.
app_sources = (fw / "src").resolve()

def source_path(entry):
    return (pathlib.Path(entry["directory"]) / entry["file"]).resolve()

def read_database():
    entries = json.loads(db_path.read_text()) if db_path.is_file() else []
    usable = []
    for entry in entries:
        tokens = command(entry)
        file = source_path(entry)
        if (file.is_relative_to(app_sources) and file.is_file()
                and file.suffix in (".cpp", ".cc", ".cxx")
                and tokens and pathlib.Path(tokens[0]).name == "riscv32-esp-elf-g++"
                and any("BOARD_IS_WAVESHARE_7B" in token for token in tokens)):
            usable.append(entry)
    print(f"Compiler database: {len(entries)} entries, {len(usable)} Tactula Waveshare C++ entries", flush=True)
    return entries, usable

entries, usable = read_database()
if not usable:
    print("Refreshing application compiler database after SDK setup", flush=True)
    subprocess.run([pio, "run", "-e", target, "-t", "compiledb"], cwd=fw, check=True)
    entries, usable = read_database()
if not usable:
    print("Building matching Waveshare SDK before reading application compiler database", flush=True)
    subprocess.run([pio, "run", "-e", target], cwd=fw, check=True)
    subprocess.run([pio, "run", "-e", target, "-t", "compiledb"], cwd=fw, check=True)
    entries, usable = read_database()

item = None
for name in ("deck_ui_fit.cpp", "agent.cpp", "wake_word.cpp", "main.cpp"):
    item = next((i for i in usable if source_path(i) == app_sources / name), None)
    if item is not None:
        break
if item is None and usable:
    item = usable[0]
if item is None:
    print("Compiler database sample:", [i.get("file") for i in entries[:25]], flush=True)
    p.error("No Tactula Waveshare application C++ command after SDK build and compiledb refresh")
print("Using compiler command for", source_path(item), flush=True)
cwd = pathlib.Path(item["directory"])
old = source_path(item)
args = command(item)
# CMake needs the real toolchain bin directory in PATH, not "." from a
# bare compiler command. Prefer an explicit database path, then the
# selected PlatformIO package. Never use an unrelated system toolchain.
core = pathlib.Path(os.environ.get("PLATFORMIO_CORE_DIR", pathlib.Path.home() / ".platformio-pioarduino"))
tool_name = "riscv32-esp-elf-g++"
compiler_token = pathlib.Path(args[0])
candidates = []
if compiler_token.is_absolute() or len(compiler_token.parts) > 1:
    candidates.append((cwd / compiler_token).resolve())
candidates.append(core / "packages" / "toolchain-riscv32-esp" / "bin" / tool_name)
compiler_path = next((x.absolute() for x in candidates
                      if x.is_file() and os.access(x, os.X_OK)
                      and x.with_name("riscv32-esp-elf-gcc").is_file()), None)
if compiler_path is None:
    p.error("Matching P4 compiler not found: " + ", ".join(map(str, candidates)))
compiler = str(compiler_path)
print("Using P4 compiler:", compiler, flush=True)
out = root / "build" / a.module
out.mkdir(parents=True, exist_ok=True)
if a.module == "voice-assist":
    # The licensed built-in bell now belongs to the installable module.
    raw = base64.b64decode((root / "modules/voice-assist/assets/wake_word_triggered.flac.b64").read_text())
    identity = hashlib.sha1(b"blob %d\0" % len(raw) + raw).hexdigest()
    if identity != "414e80890e58d1df7417fa24d94ed1fa7edb7df2":
        raise RuntimeError("Voice bell source hash mismatch")
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        raise RuntimeError("Install ffmpeg to build the Voice Assist module")
    pcm = subprocess.run([ffmpeg, "-nostdin", "-v", "error", "-f", "flac", "-i", "pipe:0",
                          "-ac", "1", "-ar", "16000", "-f", "s16le", "pipe:1"],
                         input=raw, stdout=subprocess.PIPE, check=True, timeout=30).stdout
    if not pcm or len(pcm) % 2 or len(pcm) > 64000:
        raise RuntimeError("Invalid Voice bell PCM")
    samples = struct.unpack("<%dh" % (len(pcm)//2), pcm)
    peak = max(abs(v) for v in samples)
    if not peak:
        raise RuntimeError("Voice bell decoded to silence")
    if peak < 12000:
        samples = tuple(round(v*12000/peak) for v in samples)
    header = "// Generated from CC BY 4.0 Home Assistant Voice PE bell; see assets/NOTICE.md\n#pragma once\n#include <stdint.h>\nalignas(4) static const int16_t kVoiceWakeChime[] = {\n"
    header += ",\n".join(",".join(str(v) for v in samples[i:i+16]) for i in range(0,len(samples),16)) + "\n};\n"
    (out / "tactula_voice_chime_data.h").write_text(header)
    print("Voice Assist: embedded bell PCM", len(pcm), "bytes", flush=True)
frontend_objects = []
private_tflm_flags = []
if not archives:
    sdk_roots = set()
    for token in args[1:]:
        if token.startswith("-I"):
            token = token[2:]
        candidate = (cwd / token).resolve()
        for parent in (candidate, *candidate.parents):
            if parent.name == "esp32p4" and (parent / "lib").is_dir():
                sdk_roots.add(parent / "lib")
    build_dir = pathlib.Path(os.environ.get("PLATFORMIO_BUILD_DIR", str(fw / ".pio/build")))
    build_dir = (fw / build_dir).resolve() / "waveshare_esp32p4_7b_tactula"
    def pick(paths, name):
        matches = sorted(set(x.resolve() for x in paths))
        if len(matches) != 1:
            raise SystemExit(f"Expected exactly one {name} archive, found: {matches}")
        return matches[0]
    print("P4 SDK library roots:", *sorted(sdk_roots), sep="\n", flush=True)
    print("Frontend archive search directory:", build_dir, flush=True)
    sdk_archives = [x for d in sdk_roots for x in d.glob("*.a")]
    # The stock SDK TFLM and ESP-NN archives are non-PIC. Never link them.
    build_pic_tflm = runpy.run_path(str(root / "scripts/build_voice_pic_tflm.py"))["build_pic_tflm"]
    tflm_archive, private_tflm_flags = build_pic_tflm(out, compiler)
    archives.append(tflm_archive)
    # The frontend belongs to the module, not the firmware SDK. Compile the
    # same pinned upstream sources with the matching P4 toolchain. Upstream
    # CMake builds src/*.c with include/ and src/ include directories.
    frontend = out / "esp-micro-speech-features"
    revision = "351c4c69530f5a802da5433581c4863afadf0a00"
    if not (frontend / ".git").is_dir():
        frontend.mkdir(parents=True, exist_ok=True)
        subprocess.run(["git", "init", str(frontend)], check=True)
        subprocess.run(["git", "-C", str(frontend), "remote", "add", "origin",
                        "https://github.com/esphome-libs/esp-micro-speech-features.git"], check=True)
    current = subprocess.run(["git", "-C", str(frontend), "rev-parse", "HEAD"],
                             capture_output=True, text=True)
    if current.returncode or current.stdout.strip() != revision:
        subprocess.run(["git", "-C", str(frontend), "fetch", "--depth=1", "origin", revision], check=True)
        subprocess.run(["git", "-C", str(frontend), "checkout", "--detach", revision], check=True)
    private_tflm_flags += ["-I" + str(frontend / "include"), "-I" + str(frontend / "src")]
    sources = sorted((frontend / "src").glob("*.c"))
    if len(sources) != 17:
        raise SystemExit(f"Unexpected pinned frontend source count: {len(sources)}")
    gcc = compiler.rsplit("-", 1)[0] + "-gcc"
    # Copy board ABI, definitions and include paths; never pass C++ language
    # or exception flags to the C frontend compiler.
    cflags = []
    take = False
    for token in args[1:]:
        if take:
            cflags.append(token)
            take = False
        elif token in ("-I", "-D", "-isystem"):
            cflags.append(token)
            take = True
        elif token.startswith(("-I", "-D", "-isystem", "-march=", "-mabi=", "-mcmodel=", "-msmall-data-limit=")):
            cflags.append(token)
    for index, source in enumerate(sources):
        obj = out / f"frontend-{index}.o"
        print("Compiling private frontend:", source, flush=True)
        subprocess.run([gcc, *cflags, "-I" + str(frontend / "include"), "-I" + str(frontend / "src"),
                        "-std=gnu17", "-Os", "-fPIC", "-mno-relax", "-fno-lto",
                        "-fno-stack-protector", "-ffunction-sections", "-fdata-sections",
                        "-fvisibility=hidden", "-c", str(source), "-o", str(obj)], cwd=cwd, check=True)
        frontend_objects.append(obj)

print("Voice probe archives:", *archives, sep="\n", flush=True)
# Keep private model data and all artifacts out of source control.
if a.module == "voice-assist-probe":
    (out / "probe_model.h").write_text(
        "#pragma once\n#include <stdint.h>\n#include <stddef.h>\n"
        "alignas(16) static const uint8_t probe_model[] = {\n" +
        ",\n".join(",".join(str(b) for b in model[i:i+24]) for i in range(0, len(model), 24)) +
        "\n};\nstatic constexpr size_t probe_model_size=sizeof(probe_model);\n"
        "static constexpr unsigned probe_step_ms=" + str(a.step_ms) + ";\n"
        "static constexpr bool probe_is_synthetic=" + ("false" if a.model else "true") + ";\n")
cmd = [compiler, "-I" + str(root / "sdk/include"), "-I" + str(out), "-DTF_LITE_STATIC_MEMORY", *private_tflm_flags]
skip = False
for tok in args[1:]:
    if skip:
        skip = False
        continue
    if tok in ("-o", "-MF", "-MT", "-MQ"):
        skip = True
        continue
    if tok in ("-c", "-MMD", "-MD", "-MP", "-fno-pic", "-fno-PIC", "-fno-pie",
               "-fno-PIE", "-fexceptions", "-frtti") or tok.startswith(("-flto", "-MF", "-MT", "-MQ", "-fstack-protector")):
        continue
    if not tok.startswith("-") and (cwd / tok).resolve() == old:
        continue
    cmd.append(tok)
obj = out / "probe.o"
debug = out / ("native-" + a.module + ".debug.elf")
elf = root / "build" / ("native-" + a.module + ".elf")
# Do not leave an old installable ELF after a failed new build.
elf.unlink(missing_ok=True)
subprocess.run(cmd + ["-Os", "-fPIC", "-fno-lto", "-fno-exceptions", "-fno-rtti",
                      "-fno-stack-protector", "-fvisibility=hidden", "-ffunction-sections",
                      "-fdata-sections", "-fno-merge-constants", "-mno-relax",
                      "-fno-jump-tables", "-fno-tree-switch-conversion",
                      "-c", str(root / "modules" / a.module / ("probe.cpp" if a.module == "voice-assist-probe" else "voice.cpp")), "-o", str(obj)],
               cwd=cwd, check=True)
# Link archive implementations locally; do not import TFLM symbols from the host.
subprocess.run([compiler, "-nostdlib", "-nostartfiles", "-shared", "-mno-relax",
                "-Wl,-e,app_main", "-Wl,--gc-sections", "-Wl,-Bsymbolic",
                "-Wl,--exclude-libs,ALL", "-Wl,-Map," + str(out / "link.map"),
                str(obj), *map(str, frontend_objects), "-Wl,--start-group", *map(str, archives), "-Wl,--end-group",
                "-o", str(debug)], check=True)
prefix = compiler.rsplit("-", 1)[0]
imports = subprocess.check_output([prefix + "-nm", "-D", "-u", str(debug)], text=True)
(out / "imports.txt").write_text(imports)
with (out / "layout.txt").open("w") as report:
    subprocess.run([prefix + "-readelf", "-W", "-S", "-r", "-s", "-d", str(debug)], stdout=report, check=True)
    subprocess.run([prefix + "-size", "-A", str(debug)], stdout=report, check=True)
exports = set(re.findall(r'\{"([^"]+)",\s*reinterpret_cast', (fw / "src/deck_native_runtime.cpp").read_text()))
exports.add("__dso_handle")
undefined = {line.split()[-1] for line in imports.splitlines() if line.strip()}
missing = undefined - exports
# Explicitly forbid inference/frontend imports even if a later host exposes them.
forbidden = {s for s in undefined if re.search(r"tflite|tensorflow|Frontend|TfLite|flatbuffers|esp_nn", s, re.I)}
print("Dynamic imports:", imports, flush=True)
if missing or forbidden:
    raise SystemExit("No installable ELF: unresolved host imports: " + ", ".join(sorted(missing | forbidden)))
# Current loader constructor support has not been established. Fail closed on
# dynamic initializers instead of attempting to run a partially initialized C++ ELF.
sections = subprocess.check_output([prefix + "-readelf", "-W", "-S", str(debug)], text=True)
for line in sections.splitlines():
    match = re.search(r"\s(?:\.init_array(?:\.\S+)?|\.preinit_array|\.ctors(?:\.\S+)?)\s+\S+\s+\S+\s+\S+\s+([0-9a-fA-F]+)", line)
    if match and int(match.group(1), 16):
        raise SystemExit("No installable ELF: non-empty static constructor section; inspect layout.txt")
subprocess.run([prefix + "-strip", "--strip-unneeded", "--remove-section=.comment",
                "--remove-section=.dynamic", "--remove-section=.xt.lit",
                "--remove-section=.xt.prop", "--remove-section=.xtensa.info",
                "-o", str(elf), str(debug)], check=True)
print("Experimental ELF:", elf, elf.stat().st_size, "bytes")
print("Inspect relocation/section compatibility in", out / "layout.txt", "before installing")
