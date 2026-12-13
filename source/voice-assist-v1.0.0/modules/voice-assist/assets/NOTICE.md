# Voice wake chime

`wake_word_triggered.flac` is part of [Home Assistant Voice Preview Edition Sounds](https://github.com/esphome/home-assistant-voice-pe/tree/dev/sounds), © 2024 [Clayton Charles Tapp](https://www.cctaudio.com/), licensed under [Creative Commons Attribution 4.0 International](https://creativecommons.org/licenses/by/4.0/).

Source: https://github.com/esphome/home-assistant-voice-pe/blob/dev/sounds/wake_word_triggered.flac

Original Git blob: `414e80890e58d1df7417fa24d94ed1fa7edb7df2`. The base64-encoded vendored FLAC decodes to the unchanged original. Tactula resamples it from 48 kHz mono to 16 kHz mono signed 16-bit PCM for local playback, with a minimum peak of 12000 applied if needed.

Build dependency (Voice Assist extension only): FFmpeg on the build host. No runtime decoder, internet connection or SD card is required for this sound. The bell is selectable for either voice cue; users may instead choose the original electronic beep, silence, or a short WAV from the local sound library. The default ending cue remains the electronic beep.
