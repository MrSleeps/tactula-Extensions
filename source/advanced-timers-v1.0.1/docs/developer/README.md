# Tactula extension developer guide

Native extensions add widgets, settings and functionality to Tactula without rebuilding the device firmware. They are compiled position-independent ELF modules, loaded by the firmware at runtime. This guide covers the V3 ABI 1 interface, not the old built-in widget implementation.

- [Getting started and your first extension](getting-started.md)
- [Lifecycle, memory and rendering](lifecycle-and-rendering.md)
- [Exchange operations: complete API reference](exchange-reference.md)
- [Host functions: networking, images, theme and voice](host-functions.md)
- [Configuration pages and browser hooks](configuration-pages.md)
- [Building, testing and releasing](building-and-releasing.md)
- [Example: minimal text widget](examples/hello-tactula.cpp)
- [SDK header](../../sdk/include/tactula_module_sdk.h) (exact C declarations)
- [Runtime import inventory](runtime-imports.md)

## Before you start

There are three boards: Guition JC3248W535 (ESP32-S3/Xtensa), Guition JC8012P4A1C (ESP32-P4/RISC-V) and Waveshare 7B (ESP32-P4/RISC-V). One compatible P4 ELF can serve both P4 boards, but an architecture match does not guarantee hardware support. Voice Assist is Waveshare-only.

The module ABI is append-only. An ABI number of 1 does not mean every operation is available in every firmware version. Build against the intended firmware SDK, check the API structure size before using appended function pointers, and handle unsupported exchange operations. The header and runtime inventory in this guide were checked against firmware commit `0a23b92cf859806c3e1916c93ec4cae42654d900`. The exact header shipped with a release remains authoritative for that release.

Native modules are trusted code running with firmware privileges, not a sandbox. Avoid direct hardware, global firmware state, arbitrary network access from the UI thread and callbacks that can survive unloading. Use the host APIs. Do not run untrusted binaries.

The examples illustrate the interface; compile and test on your target hardware before distributing a module. Public catalogue inclusion is a separate signed release process.
