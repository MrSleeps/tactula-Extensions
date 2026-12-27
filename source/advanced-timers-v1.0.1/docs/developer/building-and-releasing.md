# Building, testing and releasing

## Toolchain

Use the same firmware checkout, pinned PlatformIO toolchain, framework and LVGL headers as your target device. V3 standard firmware environments:

| Board | Environment | Module architecture |
| --- | --- | --- |
| Guition S3 | jc3248w535_tactula | esp32s3 (Xtensa) |
| Guition P4 | jc8012p4a1c_tactula | esp32p4 (RISC-V) |
| Waveshare P4 | waveshare_esp32p4_7b_tactula | esp32p4 (RISC-V) |

The official builder uses the Waveshare P4 SDK for P4 modules. Generate the compilation database for the intended environment using PlatformIO (one build at a time in a checkout):

```sh
pio run -e jc3248w535_tactula -t compiledb
# Or for the P4 SDK:
pio run -e waveshare_esp32p4_7b_tactula -t compiledb
```

Use separate checkouts/output directories per architecture to avoid mixing compiler flags and files. Copy [build-hello-tactula.py](examples/build-hello-tactula.py) into your workspace's scripts directory and [hello-tactula.cpp](examples/hello-tactula.cpp) into modules/hello-tactula/hello.cpp. Run:

```sh
python3 scripts/build-hello-tactula.py --firmware /path/to/firmware
```

The example derives compiler/include flags from the selected firmware compile database, compiles PIC with no LTO, exceptions or RTTI, links a shared ELF with app_main as entry, audits undefined imports using the target nm and strips nonessential sections. Architecture-specific flags follow the existing module build scripts (Xtensa -mno-text-section-literals, RISC-V -mno-relax). Use the actual toolchain, not the desktop compiler. Keep an unstripped local copy for diagnostics if needed. The included example is source, not a precompiled or hardware-certified binary.

## Packaging and compatibility

Firmware Builder expects `scripts/build-<id>.py --firmware <checkout>` and `build/native-<id>.elf`. The builder validates 32-bit little-endian shared ELF type and target machine (94 Xtensa, 243 RISC-V), audits size and appends the 48-byte TACTMOD1 footer: 8-byte magic, 32-byte NUL-padded ID, 4-byte little-endian ABI, 4-byte S3LE/P4LE tag. That footer identifies the binary; it is not a signature. Advanced modules with web assets use builder packaging; prefer the existing examples rather than inventing an asset format.

A module release has its own numeric version, build sequence and minimum firmware. Use an explicit board list and ensure the firmware actually implements all used hooks. Do not assume ABI 1 means a new function works on earlier firmware. Build all declared architectures from the same module commit and the intended firmware SDK commits. Keep diagnostic builds separate.

## Test checklist

- Build and audit imports for each declared architecture; check packaged size and ID.
- Install and start on each supported board, including both P4 boards when applicable.
- Add several widgets, change selections, theme and page sizes; test empty/missing entities and HA reconnect.
- Test each action and PIN-protected detail view, and failure/backpressure of asynchronous jobs.
- Stop/start, replace, reboot with autostart and uninstall; check memory recovery and screen responsiveness.
- Confirm incompatible boards and old firmware do not offer or accept the release.
- Test signed catalogue refresh, installation, update and rollback, and verify the user guide matches the released features.

## Official release

Keep metadata, source, SDK and USER_GUIDE.md in the development workspace. Merge tested changes; choose a new semantic version in Firmware Builder and create a coordinated release batch. After testing, publish all targets with the correct minimum firmware (3.0.0 for Beta 1 where applicable). The publisher signs the architecture-specific board list, ABI, version, sequence, size, URL and SHA-256, then commits the source snapshot, binaries, manifests, catalogues and documentation together. The public repository does not inherit development history.

The signing key belongs to the official publisher, never in your module or source tree. A third-party author can build and manually test a trusted module but cannot self-add to the official signed catalogue without an authorised release process. Published versions are immutable; bump the version for corrections. Do not disable signature checks or rollback protection.

For the source release workflow see the [release protocol](../EXTENSION_RELEASES.md).
