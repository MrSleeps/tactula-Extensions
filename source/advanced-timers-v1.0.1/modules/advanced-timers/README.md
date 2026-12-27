# Advanced Timers native extension

The Tactula 3.3-compatible update adds shared room/global timers, native Assist satellite routing through HA integration 0.2.0, and optional repeating completion chimes. See the [user guide](USER_GUIDE.md). The Waveshare 7B with an Echo Dot and native Sonos announcement/repeat playback has been exercised; S3 and cross-room validation remain pending. Older firmware uses the existing capability-gated local behaviour.
 
See [USER_GUIDE.md](USER_GUIDE.md) for installation/setup and usage. The firmware SDK on main at `c506ddd9d1b296ee98afdec41efa1eb63c32c75a` already supplies periodic callbacks, millis, host-owned LVGL actions/theme, notification delivery, HA timer attributes and services. No firmware code or SDK ABI changes are required. Timer name entry reuses Music Assistant's native LVGL textarea/keyboard, existing themed styles and host-bound Ready action. A hidden label holds per-surface edit state and confirmed name; the keyboard draft is kept in the host-owned textarea.

Local state is bounded to six timer records, fixed-size buffers and host-owned persistent widget children. No background tasks, network jobs, raw LVGL callbacks, images, or retained API/object pointers. TICK updates the monotonic deadline and issues completion notifications even without a visible widget. A one-second frame interval renders visible widgets.

## Build

Use Firmware Builder's native extension build for `advanced-timers` against the current firmware SDK, one S3 and one P4 build. The script follows the other extension builds and checks the ELF's undefined symbols against the selected firmware runtime exports.

```sh
python scripts/build-advanced-timers.py --firmware /path/to/firmware-with-compile-commands
```

## Host tests

```sh
g++ -std=c++17 -Wall -Wextra -Werror -I sdk/include -I tests/advanced_timers_mock tests/advanced_timers_test.cpp -o /tmp/advanced-timers-test
/tmp/advanced-timers-test
python tests/test_advanced_timers_build_contract.py
```

The tests extend the existing Calendar LVGL mock with keyboard/textarea functions to exercise timer logic, render bounds, background expiry, wraparound, queue retry, HA countdown and service validation, explicit Done/Cancel/Clear, Ready routing, automatic names, limits and independent widget drafts. The build-contract regression checks that the manifest ID, source path and ELF output name match Firmware Builder on both architectures using mocked compiler subprocesses. These tests are not a substitute for ESP target builds or hardware tests.

## Hardware acceptance before releasing

- Build the matching S3 and P4 ELFs and install with the Developer tab. Check load, stop/restart and memory diagnostics on all three boards.
- Add Advanced Timers and Next Timer without HA selected. Start multiple distinct presets, pause/resume, add a minute, restart, clear, create custom hours/minutes/seconds. Verify the centred empty state, occupied card layouts, multi-page navigation and larger controls on narrow and wide layouts. Confirm Advanced Timers is under Personalise & connect and the optional Home Assistant timer field replaces the generic device selector. Type a name on each board, confirm with Done and the keyboard tick, try Clear and Cancel, start unnamed timers, and check named completion alerts. Verify day/night theme contrast and editing while another timer expires.
- Navigate away and let timers expire both separately and together. Verify notification title/name, notification queue, configured sound, wake/night behavior, returning to the timer manager and slot reuse.
- Verify a real HA Timer helper started from HA (including pause, resume, cancel and external changes). Confirm UTC timestamps, unavailable state and reconnection. Trigger local timers with HA offline.
- Confirm reboot clears running local timers and preserves preset settings. Test replacing/stopping the native module while a timer is active.
 
## SDK limitations

The native SDK offers module-scoped entity selection: the Advanced Timers settings use the standard entity policy and an optional default timer, replacing the generic device selector. The picker may still appear in local widget properties; local widgets ignore it. The SDK has no persistent module-owned timer store, HA event subscription for `timer.finished`, or general-purpose repeating alarm/audio API. The existing keyboard binding forwards Ready but not the keyboard Cancel event; Advanced Timers exposes a dedicated Cancel control like Music Assistant. This v1 uses configurable preset names and on-screen custom names, RAM timers, host notifications with optional one-shot audio, and existing HA cached attributes/services. HA automations handle HA timer completion notifications. No firmware-side special case is introduced.






### Optional SDK enhancements

Firmware with `TACTULA_CAP_NOTIFICATION_SOUND` and `TACTULA_CAP_MQTT_COMMAND`
exposes the completion sound and MQTT controls in the module settings.

With `TACTULA_CAP_NOTIFICATION_OUTPUT`, users can independently choose the
local speaker (where supported), HA media player, both, silence or inherited
notification routing. The HA player picker uses the device entity cache; no
additional entity subscriptions are required. Sound
selection follows the existing notification output, audio library and Companion
catalogue; no audio decoding or broker session is owned by this extension.
Remote commands are consumed on background ticks. Older hosts omit the new
settings and retain standard notifications. See [USER_GUIDE.md](USER_GUIDE.md)
for examples and limits. Rebuild the firmware with the matching SDK changes
before testing these enhanced features.
