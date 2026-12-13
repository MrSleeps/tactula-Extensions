"""Build a private, PIC TFLM archive with the selected P4 SDK toolchain.

Use ESP-IDF's component build rather than trying to relocate the non-PIC
Arduino archive. The first probe uses reference kernels (no ESP-NN imports).
"""
import json
import fcntl
import sys
import os
from pathlib import Path
import shlex
import subprocess

TFLM_VERSION = "1.4.4"


def build_pic_tflm(out, compiler):
    core = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio-pioarduino"))
    packages = core / "packages"
    idf = packages / "framework-espidf"
    cmake = packages / "tool-cmake/bin/cmake"
    ninja = packages / "tool-ninja/ninja"
    if not ninja.is_file():
        ninja = packages / "tool-ninja/bin/ninja"
    # Match the selected SDK, not an arbitrary system Python or ESP-IDF.
    version_file = idf / "tools/cmake/version.cmake"
    import re
    version = version_file.read_text()
    parts = [re.search(r"set\(IDF_VERSION_" + part + r"\s+([0-9]+)\)", version, re.I) for part in ("MAJOR", "MINOR", "PATCH")]
    if not all(parts):
        raise RuntimeError("Cannot determine ESP-IDF version from " + str(version_file))
    idf_version = ".".join(m.group(1) for m in parts)
    # Standalone IDF uses a larger Python dependency set than PlatformIO's
    # hybrid SDK builder. Provision it once, outside temporary worktrees.
    python_version = f"{sys.version_info.major}.{sys.version_info.minor}"
    tools = core / "tactula-voice-idf" / (idf_version + "-py" + python_version)
    python_env = tools / "python-env"
    python = python_env / "bin/python"
    idf_tools = idf / "tools/idf_tools.py"
    for path in (cmake, ninja, idf_tools, idf / "tools/cmake/project.cmake"):
        if not path.is_file():
            raise RuntimeError("Missing selected SDK build tool: " + str(path))
    project = out / "tflm-pic-project"
    main = project / "main"
    main.mkdir(parents=True, exist_ok=True)
    (project / "CMakeLists.txt").write_text(
        'cmake_minimum_required(VERSION 3.16)\n'
        'include($ENV{IDF_PATH}/tools/cmake/project.cmake)\n'
        'project(tactula_voice_pic)\n'
        'idf_component_get_property(tflm espressif__esp-tflite-micro COMPONENT_LIB)\n'
        'target_compile_options(${tflm} PRIVATE -fPIC -mno-relax -fno-lto -fno-stack-protector -fvisibility=hidden)\n'
        'add_custom_target(voice_pic DEPENDS ${tflm})\n'
    )
    (project / "sdkconfig.defaults").write_text(
        "# CONFIG_ESP_TFLITE_MICRO_USE_ESP_NN is not set\n"
        "CONFIG_COMPILER_STACK_CHECK_MODE_NONE=y\n"
    )
    (main / "CMakeLists.txt").write_text('idf_component_register(SRCS "main.c" INCLUDE_DIRS "." REQUIRES espressif__esp-tflite-micro)\n')
    (main / "main.c").write_text("void app_main(void) {}\n")
    (main / "idf_component.yml").write_text(
        'dependencies:\n  espressif/esp-tflite-micro:\n    version: "==' + TFLM_VERSION + '"\n'
    )
    build = project / "build"
    env = os.environ.copy()
    env.pop("PYTHONHOME", None)
    env.pop("PYTHONPATH", None)
    env.pop("VIRTUAL_ENV", None)
    env.update(IDF_PATH=str(idf), IDF_PYTHON_ENV_PATH=str(python_env),
               IDF_COMPONENT_MANAGER="1", IDF_TARGET="esp32p4",
               IDF_TOOLS_PATH=str(tools), IDF_PYTHON_CHECK_CONSTRAINTS="yes",
               PIP_USER="no",
               PATH=os.pathsep.join([str(Path(compiler).parent), str(cmake.parent),
                                     str(ninja.parent), env.get("PATH", "")]))
    tools.mkdir(parents=True, exist_ok=True)
    # Serialize first-time setup so two builds cannot modify the same venv.
    with (tools / "python-setup.lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        check = [str(python), str(idf_tools), "check-python-dependencies"]
        ready = python.is_file() and subprocess.run(check, env=env, cwd=project,
                                                     check=False).returncode == 0
        if not ready:
            print("Provisioning dedicated ESP-IDF Python environment:", python_env, flush=True)
            python_env.mkdir(parents=True, exist_ok=True)
            # idf_tools refuses to create a venv from inside another venv.
            base_python = getattr(sys, "_base_executable", sys.executable)
            subprocess.run([base_python, str(idf_tools), "--non-interactive", "install-python-env"],
                           env=env, cwd=project, check=True)
            subprocess.run(check, env=env, cwd=project, check=True)
        else:
            print("Reusing validated ESP-IDF Python environment:", python_env, flush=True)
    env["VIRTUAL_ENV"] = str(python_env)
    env["PATH"] = str(python.parent) + os.pathsep + env["PATH"]
    print("Using dedicated ESP-IDF Python:", python, flush=True)
    print("Building isolated TFLM", TFLM_VERSION, "with PIC; ESP-IDF", idf_version, flush=True)
    subprocess.run([str(cmake), "-S", str(project), "-B", str(build), "-G", "Ninja",
                    "-DCMAKE_MAKE_PROGRAM=" + str(ninja),
                    "-DPYTHON=" + str(python), "-DIDF_TARGET=esp32p4",
                    "-DESP_NN_OFF_PROBE=1", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"],
                   env=env, cwd=project, check=True)
    subprocess.run([str(cmake), "--build", str(build), "--target", "voice_pic",
                    "--parallel", str(min(8, os.cpu_count() or 2))],
                   env=env, cwd=project, check=True)
    archives = list(build.rglob("libespressif__esp-tflite-micro.a"))
    if len(archives) != 1:
        raise RuntimeError("Expected one private PIC TFLM archive: " + str(archives))
    component = project / "managed_components/espressif__esp-tflite-micro"
    if not (component / "tensorflow/lite/micro/micro_interpreter.h").is_file():
        raise RuntimeError("Missing private TFLM headers: " + str(component))
    # Use the exact headers and ABI defines from the private build, never
    # the SDK headers belonging to a potentially different TFLM revision.
    db = json.loads((build / "compile_commands.json").read_text())
    entry = next(x for x in db if Path(x["file"]).name == "micro_interpreter.cc"
                 and Path(x["file"]).resolve().is_relative_to(component))
    tokens = entry.get("arguments") or shlex.split(entry["command"])
    flags = []
    for i, token in enumerate(tokens):
        if token in ("-I", "-isystem") and i + 1 < len(tokens):
            val = tokens[i + 1]
        elif token.startswith("-I") and len(token) > 2:
            val = token[2:]
        elif token.startswith("-isystem") and len(token) > 8:
            val = token[8:]
        else:
            if token.startswith(("-DTF_LITE_", "-DFLATBUFFERS_")) and token not in flags:
                flags.append(token)
            continue
        path = (Path(entry["directory"]) / val).resolve()
        if path.is_relative_to(component):
            flags.append("-I" + str(path))
    if "-I" + str(component) not in flags:
        flags.insert(0, "-I" + str(component))
    if "-fPIC" not in tokens or "-DESP_NN" in tokens:
        raise RuntimeError("Private TFLM compilation did not use the expected PIC/reference flags")
    print("Private TFLM archive:", archives[0], flush=True)
    return archives[0], list(dict.fromkeys(flags))
