# Bambu printer extension

The native Home Assistant-backed printer implementation is shared by ESP32-S3 and ESP32-P4. It retains all twelve original Tactula v2 widget types, LVGL layouts and animations, AMS and external spool data, dual-nozzle temperatures, progress/layers, chamber light, error notifications and HA camera snapshots. Each widget selects a discovered printer; the Bambu printer page belongs to the extension.

Build the standard **Bambu (`bambu`)** target with architecture **ESP32-P4**, using the Waveshare Tactula firmware SDK (PR #261 or compatible successor). The standard script `scripts/build-bambu.py` outputs only `build/native-bambu.elf` for packaging; import/layout diagnostics and the unstripped ELF remain private build intermediates. P4 compiles the same module source using actual Waveshare application flags and RISC-V PIC without enabling built-in Bambu firmware files. S3 uses its Xtensa module experiment application compile database (legacy with_bambu also supported). The build retains its ELF import and architecture audit and bambu module identity. Direct LAN MQTT is not implemented in the existing working extension; the copied LAN source remains a separate diagnostic port.

Test on Waveshare: discover and select printer, all twelve widgets and both appearances, AMS unit selection and animation, camera refresh/timestamp, light action, error notifications, two printers, save/reload, stop/start and uninstall. Test S3 regression before publishing. Compilation and hardware validation are pending.

Original renderer attribution: Rafał Stolarek (Keralots), TouchDeck v1.3.0; see repository LICENSE. Adapted from Tactula v2 firmware, with original HA backend and HMS tables. Firmware supplies shared HA/network, rendering, camera and storage services.
