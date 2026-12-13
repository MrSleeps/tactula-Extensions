#!/usr/bin/env python3
"""Build the standard Bambu extension from its independent native sources."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--firmware", type=Path, required=True)
p.add_argument("--architecture", choices=("esp32s3","esp32p4"))
a = p.parse_args()
fw = a.firmware.resolve()
arch = a.architecture or os.environ.get("TACTULA_MODULE_ARCHITECTURE")
if arch is None:
    db = json.loads((fw / "compile_commands.json").read_text())
    commands = [str(i.get("arguments") or i.get("command","")) for i in db]
    architectures = set()
    if any("BOARD_IS_WAVESHARE_7B=1" in c for c in commands):
        architectures.add("esp32p4")
    if any("xtensa-esp32s3-elf" in c for c in commands):
        architectures.add("esp32s3")
    if len(architectures) != 1:
        p.error("Cannot infer target architecture; supply --architecture")
    arch = architectures.pop()
if arch not in ("esp32s3","esp32p4"):
    p.error("Unsupported target architecture")
out = root / "build"
out.mkdir(exist_ok=True)
elf = out / "native-bambu.elf"
elf.unlink(missing_ok=True)
# The proven Bambu build performs the dynamic import audit and preserves
# lifecycle sections. Diagnostic output stays private to the build checkout.
subprocess.run([sys.executable, "-u", str(root/"modules/bambu/audit_build.py"),
                "--ha-elf", "--architecture", arch, "--firmware", str(fw)],
               check=True)
candidate = out / "bambu-audit/bambu-ha-stripped.elf"
data = candidate.read_bytes()
if not 52 <= len(data) <= 512*1024-48 or data[:6] != b"\x7fELF\x01\x01" or int.from_bytes(data[16:18],"little") != 3 or int.from_bytes(data[18:20],"little") != (243 if arch == "esp32p4" else 94):
    sys.exit("Invalid or oversized native Bambu ELF")
shutil.copyfile(candidate, elf)
print("Built", elf, flush=True)
