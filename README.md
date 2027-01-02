# Tactula Extensions

Official extensions for Tactula V3. Add the features you want without changing firmware.

## Install an extension

1. Open your Tactula device's web interface and go to Extensions Manager.
2. Refresh the catalogue, select an extension and install it.
3. Start the extension if it is not already running. Enable autostart if you want it to run after a reboot.
4. Follow the module's guide below to configure its settings or add widgets to a page.

The device checks signed manifests, firmware and board compatibility before installation. Only extensions supported by your hardware are shown. Use Extensions Manager for updates and removal.

## Build your own extension

Read the [developer guide](docs/developer/README.md) for the complete SDK reference, lifecycle, rendering, Home Assistant hooks, build instructions and example source. The [SDK header](sdk/include/tactula_module_sdk.h) defines the exact interface.

## Available extensions

| Extension | Version | Supported hardware | Documentation |
| --- | --- | --- | --- |
| Advanced Timers | 1.0.1 | Guition S3, Guition P4, Waveshare 7B | [User guide](source/advanced-timers-v1.0.1/modules/advanced-timers/USER_GUIDE.md) |
| Assist Display | 1.0.0 | Guition P4, Waveshare 7B | [User guide](source/assist-display-v1.0.0/modules/assist-display/USER_GUIDE.md) |
| Bambu Lab | 1.0.0 | Guition S3, Guition P4, Waveshare 7B | [User guide](source/bambu-v1.0.0/modules/bambu/USER_GUIDE.md) |
| Calendar | 1.0.0 | Guition S3, Guition P4, Waveshare 7B | [User guide](source/calendar-v1.0.0/modules/calendar/USER_GUIDE.md) |
| Cameras | 1.0.0 | Guition S3, Guition P4, Waveshare 7B | [User guide](source/cameras-v1.0.0/modules/cameras/USER_GUIDE.md) |
| Climate | 1.0.0 | Guition S3, Guition P4, Waveshare 7B | [User guide](source/climate-v1.0.0/modules/climate/USER_GUIDE.md) |
| Clock Studio | 1.0.0 | Guition S3, Guition P4, Waveshare 7B | [User guide](source/clock-studio-v1.0.0/modules/clock-studio/USER_GUIDE.md) |
| Media Player | 1.0.0 | Guition S3, Guition P4, Waveshare 7B | [User guide](source/media-player-v1.0.0/modules/media-player/USER_GUIDE.md) |
| Music Assistant | 1.0.0 | Guition S3, Guition P4, Waveshare 7B | [User guide](source/music-assistant-v1.0.0/modules/music-assistant/USER_GUIDE.md) |
| News | 1.0.1 | Guition S3, Guition P4, Waveshare 7B | [User guide](source/news-v1.0.1/modules/news/USER_GUIDE.md) |
| Voice Assist | 1.0.0 | Waveshare 7B | [User guide](source/voice-assist-v1.0.0/modules/voice-assist/USER_GUIDE.md) |
| Weather Plus | 1.0.1 | Guition S3, Guition P4, Waveshare 7B | [User guide](source/weather-plus-v1.0.1/modules/weather-plus/USER_GUIDE.md) |

## Source code and previous versions

Every release contains its exact source, SDK, build scripts and user guide under [source/](source/). Architecture-specific binaries and signed manifests are in [releases/](releases/). Previous release snapshots retain their original documentation.

Device catalogues: [ESP32-S3](catalogue.json) and [ESP32-P4](catalogue-esp32p4.json). These files are intended for the device, not manual installation.

Native extensions run with firmware privileges. Install only extensions you trust.
