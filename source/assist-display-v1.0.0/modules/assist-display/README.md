# Assist Display (Tactula 3.3)

Lightweight, independent native module; the host owns the bounded LVGL drawing
surface because extensions cannot retain native callback pointers or a global layer.
Uses ABI 1 optional `TACTULA_X_VOICE_ORB` and `TACTULA_X_MQTT_COMMAND`.
Direct web pairing requires `TACTULA_CAP_ASSIST_PAIRING`; older candidate firmware
can still use optional MQTT forwarding. No Companion or HA custom integration is required.
The first registered widget is an optional plain status tile; no tile is needed
to use the overlay. Generated settings use the existing extension field UI.

Build using `scripts/build-assist-display.py --firmware <matching firmware source>`.
The output is `build/native-assist-display.elf`; the normal builder signs and publishes
architecture-specific packages with the declared board scope after validation.

## Hardware acceptance

Waveshare 7B pairing with a techo5 Echo Dot has been exercised. The signed manifest initially declares P4 boards only; S3 remains a future validation target. The remaining checklist is not a claim of completed hardware validation.

- Build firmware and module for ESP32-S3, Guition ESP32-P4 and Waveshare ESP32-P4 7B.
- Validate the import audit and native load/unload/reload, memory headroom and frame times.
- Install module without Voice Assist and with it independently running; voice functionality
  and audio routing must be unchanged.
- Pair from the web UI, including a 68-character satellite ID, refresh entity choices,
  save/unpair/re-pair, reboot, disconnect and reconnect without stale states.
- Check all four phases, phase changes, rapid transitions, optional listening and captions.
- Test active heartbeats, stale messages, unknown/unavailable satellite, broker reconnect,
  stopped automation, module disable, reboot and touch dismissal.
- Confirm both screen-off modes, scheduled and manual night dimming, dashboard lock,
  OTA/system screens, editing, navigation and photo frame interactions.
- Verify the existing dashboard is restored and that captions cannot linger across turns.
- Use an Echo Dot and an external Sonos reply: compare visual phase duration with actual
  playback and document any difference.

No release or hardware validation is claimed by the host-side tests.
