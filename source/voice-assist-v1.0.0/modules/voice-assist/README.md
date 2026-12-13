# Voice Assist
Requires matching firmware PR #261 (Waveshare ESP32-P4 7B) and this module build.
The extension owns private TensorFlow/microfrontend inference, the complete HA
Assist pipeline and conversation state machine (VAD, Single Command/Continuous,
TTS streaming, selected wake/end cues, mic tests), the validated versioned
settings record and its dynamically installed Voice web page. Inference runs on
its dedicated P4 worker; conversation runs on the capture/session task and is
joined before unloading. Firmware provides audio drivers, bounded PCM queues,
authenticated HA transport, asset caching, storage and legacy HTTP adapters.
Existing uploaded models and voice settings are retained; legacy NVS values are
imported when the extension first starts. The old settings records are retained
for rollback. Start the extension before using its Voice menu. One Save voice
button commits the whole configuration. No Voice page or active capture when
the module is stopped; unload cancels an active session and waits for callbacks.

Acceptance: build with the matching SDK; check the import audit; install and
start, confirm the Voice menu is module-provided; check model upload and
settings restore; test local and Companion cues, Single Command and Continuous,
mic test, stop/start during a conversation, auto-start after reboot, stable
screen and dropped frames under portal load, and memory recovery. Do not publish
until hardware validation passes.

## Room-aware Assist

With firmware exposing the MQTT discovery identity in the session snapshot,
Voice Assist resolves the exact MQTT device identifier to its HA registry ID at
session start and sends `device_id` on every Assist pipeline run, including
continuous turns. Assign the Tactula device to an area in Home Assistant; no
room or device-ID setting is required. Old firmware, unregistered devices and
failed lookups still allow ordinary voice commands without a device ID. The
session event log reports whether the ID was resolved. Verify singular local
light commands, explicit cross-room commands, continuous turns, missing-device
fallback and moving the Tactula to another HA area before publishing.

## Wake-word sensitivity

The Voice page exposes the saved detection threshold (1–100%, default 50%).
Higher values are less sensitive; 100% effectively disables detection. Saving
only the threshold while listening joins and reloads the inference worker via
the existing retry path, without changing the saved enable preference or
intentionally cancelling an Assist session. Other model parameters still require
stopping listening. No settings schema or firmware ABI change is needed.

Hardware acceptance: change 50% to 80% while listening, confirm the worker
restarts and diagnostics show the new threshold; trigger a genuine wake word,
check TV false positives, restore the default, change while disabled and verify
reboot persistence. Check saving during a conversation does not cancel it and
that listening resumes afterwards. Confirm other model parameters remain locked
while listening.

## MQTT voice controls and external speech

Requires the matching firmware SDK with the voice control bridge. When this
provider is running, MQTT discovery adds three per-device switches: Internal
speaker, Microphone and Continuous conversation. Existing installations default
to speaker and microphone on; settings persist and are shared with the Voice
page. Switching the internal speaker off forces Single Command; Continuous
cannot be enabled until the speaker is on. Switching the microphone off stops
capture and wake-word detection, cancels the session, and blocks manual starts
and mic tests. The saved wake-word preference is not erased. Re-enable the
microphone to resume the saved listener. This is a software privacy control,
not a physical disconnect.

Only **spoken replies** are delegated. Wake/listening and end cues remain local
and retain their own configured sound/silent choices. Incoming announcements
are unaffected. With Internal speaker off the provider publishes UTF-8 reply
text (not the user's command) as a non-retained MQTT event to
`tactula/<device-suffix>/voice/reply`, where `<device-suffix>` is the existing
six-character MQTT transport identifier. Home Assistant can subscribe and call
`tts.speak` on any desired media player. No external player is configured in
Tactula. If MQTT is unavailable, the session reports an error instead of
unexpectedly speaking locally. Reply events are best-effort and never retried
after disconnect. Old firmware continues local speech without these switches.

Hardware acceptance: verify discovery and removal on start/stop, switch state
replay, reboot and web/MQTT sync; check Single Command interlock in both UIs;
verify one non-retained reply (including longer and repeated replies) and both
local cues; stop or disconnect MQTT and confirm no stale speech. Test mic mute
while idle, wake-listening, mic test and mid-command; verify no PCM capture or
new session while off, incoming TTS remains available, and saved listening
resumes after re-enable. Check continuous/local behaviour on old and new SDKs.

## MQTT announcements

Requires the matching announcement-capable firmware. Publish a non-retained
JSON object to `tactula/<device-suffix>/voice/speak` with `text` (1–1024 UTF-8
bytes) and `sent_at` (current Unix seconds). The firmware rejects stale or
future-dated requests; keep commands non-retained. A single pending message
waits for the current conversation/audio to finish (expires after 60 seconds).
The module samples the internal speaker setting when playback begins. With
speaker on, it fetches the selected Assist pipeline's TTS voice and streams
16 kHz mono WAV through the existing local speaker at the saved local volume.
With speaker off, it publishes text on the existing `voice/reply` event for
the HA external speaker automation. No STT, microphone capture, cues, visual
notification, screen wake or continuous conversation is started. Microphone
mute does not prevent announcements. A busy/full or expired request is dropped;
there is no persistent queue or retry. Never publish a reply back to speak.

Home Assistant example (replace the device suffix):

```yaml
action: mqtt.publish
data:
  topic: tactula/abcdef/voice/speak
  payload: "{{ {'text': goodnight_message | trim, 'sent_at': now().timestamp() | int} | to_json }}"
  retain: false
```

Acceptance: local and external modes, muted microphone, speech received during
Single Command, no self-trigger or chime, volume changes, stale/oversize/invalid
commands, provider stop/unload and older-host conversation compatibility.

## Wake-word recognition diagnostics

The Voice page shows the recent (~5 seconds of captured PCM) smoothed and raw model peaks, PCM peak dBFS and saturated samples, alongside the host's estimated noise floor. No recordings are retained by these diagnostics. Compare repeated wake-word attempts in silence and with music playing; the raw model score is not the detection decision. A lower detection threshold or shorter sliding window can increase false activations. Keep feature step and model arena at the model's manifest values. The optional separate microphone readings require a host exposing `mic_diagnostics`; older hosts still show the combined measurements.

## Microphone input

On supporting Waveshare firmware, Voice → Microphone input lets you select the codec gain (0–37.5 dB in supported hardware steps), digital boost (0–24 dB), and combined or individual microphone input. Apply separately from Save voice; settings are retained across reboots. Defaults are 34.5 dB, 6 dB and Combined. Compare individual microphone levels and wake confidence before raising boost; avoid clipping. Home Assistant discovers the gain and source selects and boost number under the device's configuration entities. Older firmware hides the controls.
