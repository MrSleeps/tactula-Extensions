#!/usr/bin/env python3
"""Build Voice Assist using the proven private PIC TensorFlow build."""
from pathlib import Path
import runpy
import sys
sys.argv.extend(["--module", "voice-assist"])
runpy.run_path(str(Path(__file__).with_name("build-voice-assist-probe.py")), run_name="__main__")
