# Advanced Timers

Advanced Timers adds independent countdowns to your Tactula dashboard. It is designed for the 3.5-inch S3 and the two supported P4 screens, without needing Home Assistant for local timers.

## Set up

Install Advanced Timers when it is available in Extensions > Discover, or install the matching development ELF for testing. Enable autostart if appropriate. In Pages & tiles add:

- **Advanced Timers** (4 × 4): the local timer manager. Give it a large tile, especially on the S3. Larger displays show occupied timer cards in two columns, with more rows when space allows.
- **Next Timer** (2 × 1): the soonest running local countdown, its name and active/finished counts. This is a read-only widget.
- **Home Assistant Timer** (2 × 2 or larger): optional controls for one existing Home Assistant `timer.*` helper. Select the entity in Properties. Add another widget for each helper you want to control (up to eight configured entities).

In the web portal, find **Advanced Timers** under **Personalise & connect**. Configure presets without choosing an entity. The optional **Select Home Assistant timer** field sets a default for Home Assistant Timer widgets; individual widget selections override it. Local widgets ignore the default and work without any HA entity.


### ESP32-S3 loader compatibility

If Advanced Timers fails to start with `Unmapped relative relocation` / `ret=-22`,
update to firmware containing the Xtensa one-past-`.bss` relative relocation fix
(Firmware PR #356). The compiler can emit a legal array-end comparison pointer
at the exact boundary of `.bss`; older loaders reject it. The same S3 ELF can be
reused after updating the firmware. This fix does not change P4 loading or timer
behaviour.

## Local timers

Tap a quick preset to immediately start a new timer. The default durations are 1, 5, 10 and 30 minutes. In the device web portal, open Advanced Timers and change each preset's name and minutes; the new settings apply to subsequently created timers.

For a different duration:

1. Tap **Custom** and adjust hours, minutes and seconds.
2. Tap the name field to open the same style of touchscreen keyboard used by Music Assistant. Type a name, then tap **Done** or the keyboard's tick/Enter key to accept it. **Cancel** returns without changing the name; **Clear** empties the draft. Confirm an empty name for an automatic name such as Timer 1.
3. Alternatively, tap **Preset name** to cycle through the configured preset names and the default custom name. Set the optional default custom name in the web portal.
4. Tap **Start** to start the timer. The name is limited to 48 UTF-8 bytes. Durations range from one second to 23:59:59.

Use the explicit Cancel button below the keyboard; the existing firmware keyboard action bridge forwards Ready, not the keyboard's separate Cancel event. Enlarge the tile if the keyboard does not fit. Leaving/recreating the page can discard an unfinished custom timer draft, but does not affect running timers.

Up to six timer slots are available. Only occupied timers are displayed, including completed timers awaiting clearance. When no timers exist, quick presets and Custom are centred. When the number of timers exceeds the tile capacity, the arrows browse pages of timer cards; a new timer selects its page. Controls pause/resume, add one minute (up to the duration limit), restart at the original duration, and cancel. Completed timers remain available to restart until cleared. Clear or cancel a slot to reuse it. The progress bar shows elapsed progress.

Timers keep counting while you visit another page or turn the screen off, as long as Tactula and the extension are running. They use monotonic time and do not require Wi-Fi or a synchronized clock. Reboot, stopping/uninstalling the extension or firmware/extension updates clear local timer state. Preset settings survive.

## Completion alerts

A completed local timer sends a persistent notification via the existing Tactula notification system. The countdown uses a monotonic deadline; if the last displayed frame still reads a positive second, the alert allows a refresh to show zero first (at most one additional background tick under normal scheduling). Timers on other pages continue to finish on the background tick. Configure visual alerts, wake behavior, night respect and audio outputs under **Notifications** in the web portal. On firmware supporting the new SDK, choose **Timer finished sound** in **Advanced Timers** to override only the completion sound; blank inherits Notifications. With output-capable firmware, choose an independent output (see below); older firmware uses the existing notification outputs. On compatible firmware, **Repeat sound until dismissed** is enabled by default. The presented completion notification repeats its chime until dismissed (on-screen or remotely). Each waiting timer alert sounds when presented. Disable the option for a one-shot sound. The remote sound's measured duration is used when available; otherwise **Sound length if unknown (seconds)** gives an estimate (default 10 seconds; set 0 for one-shot if unknown). Choose a value at least as long as the clip to avoid interrupting long files. Silent and night settings still apply, and an in-flight sound may finish after dismissal. Older firmware continues to play once. Remote sounds may replace music in normal playback mode; use Audio > Announcement on compatible players such as Sonos. Dismiss the notification separately from clearing the finished timer slot.

Notifications can wait behind other system popups and have a bounded queue. Timer completion is still visible in the manager even if a notification cannot be displayed. Do not rely on timers for safety-critical reminders.

## Home Assistant timers

Create a Timer helper in Home Assistant and select its entity in the Home Assistant Timer widget, or use the optional default set under Advanced Timers. Its displayed countdown is calculated from the cached `finishes_at` timestamp and synchronized UTC clock when active, or the reported remaining/duration when paused/idle. Start, pause, resume and cancel use Home Assistant services; the tile waits for HA state rather than assuming a command succeeded.

If disconnected or the needed attributes/clock are unavailable, the tile reports unavailable or shows an unknown countdown. Home Assistant remains the source of truth. Local timers are not synchronized between devices. Use Home Assistant automations (for example a `timer.finished` event) for completion alerts on HA timers; this extension does not infer HA completion from idle state.

The original clock-tile countdown and its Time > Countdown timer alarm settings are unchanged.






## Custom completion sound and remote control

These optional controls appear only on firmware that supports the new native
notification sound and MQTT command SDK. Older firmware retains normal local
timer features and the default notification sound.

- Upload a WAV on the Tactula **Audio** page, then choose it in **Advanced Timers > Timer completion sound**.
- For Home Assistant, enter a `media-source://` URI or HTTP(S) media URL. Remote audio and a media player must be configured under Audio / Notifications.
- If Companion is paired, refresh sounds in Audio and select its uploaded sound in Advanced Timers. Companion media plays through the configured Home Assistant player; local speaker playback needs a local WAV.
- **Timer sound output**: Use notification settings (default), Tactula speaker, Home Assistant player, Both, or Silent (visual alert only). Local options appear only on boards with a supported local playback driver (S3 and Waveshare 7B; not JC8012P4A1C).
- **Home Assistant media player**: pick a discovered player from the entity cache or enter its entity ID (e.g. `media_player.bedroom`). Blank inherits the Audio page default player. This selection applies only for Home Assistant player or Both. Refresh the HA entity list in Pages & tiles if needed.
- For Both, choose a local uploaded WAV that can also be served to Home Assistant. Companion sounds and HA/HTTP media URLs play remotely only; they cannot be played through the local speaker directly. If no explicit sound is chosen, local/remote inherit the corresponding Notifications sound; remote playback needs a configured media source. Explicit routing is chime-only and respects master Audio and notification night settings.
- The selected sound is used for all local timer completions (including MQTT-created timers), not HA timer helpers. Global audio and night settings still apply. Clear the field to inherit the notification default. The SDK limits the sound reference to 128 UTF-8 bytes.

### Find your MQTT device ID

Enable MQTT in Tactula, confirm it is connected to your broker, keep Advanced
Timers running, and leave **Allow MQTT timer control** enabled.

Each Tactula has a stable MQTT transport ID: six lowercase hexadecimal
characters derived from its hardware MAC address. This is **not** the device
name, hostname, Home Assistant entity ID or Home Assistant's internal device
registry ID.

In Home Assistant:

1. Open **Settings > Devices & services > MQTT > Devices** and find the
   Tactula you want to control. Note the entity ID of one of its MQTT
   entities (for example its Screen light).
2. In **Developer tools > Template** (called **Tools** on newer HA versions),
   paste the following, substituting that entity ID:

```jinja
{{ device_attr('light.example_tactula_screen', 'identifiers') }}
```

3. Find the MQTT identifier, for example `('mqtt', 'tactula_a1b2c3')`.
   Remove the leading `tactula_`. The transport ID is `a1b2c3`.

Alternatively, in Home Assistant's MQTT integration configuration, use
**Listen to a topic** with `tactula/+/status`. Each Tactula publishes retained
online/offline status to `tactula/<transport-id>/status`. Read the middle
segment from the message topic. MQTT Explorer or another authenticated MQTT
client can also show these topics.

The command topic for the example device is:

```text
tactula/a1b2c3/extensions/advanced-timers/set
```

Replace `a1b2c3` in all examples with your own device's transport ID. The
command prefix is always `tactula/`, even if you have changed the Home
Assistant MQTT discovery prefix.

### Start a local timer remotely

In Home Assistant **Developer tools > Actions**, switch to YAML mode and run
the following action. You can also use it as an action in an automation or
script. This starts a named ten-minute timer:

```yaml
action: mqtt.publish
data:
  topic: "tactula/a1b2c3/extensions/advanced-timers/set"
  retain: false
  payload: >-
    {{ {"action":"start","text":"Pasta","number":600,
        "sent_at":as_timestamp(now()) | int} | to_json }}
```

To start an unnamed 30-second timer (Tactula chooses a name such as Timer 1):

```yaml
action: mqtt.publish
data:
  topic: "tactula/a1b2c3/extensions/advanced-timers/set"
  retain: false
  payload: >-
    {{ {"action":"start","number":30,
        "sent_at":as_timestamp(now()) | int} | to_json }}
```

The duration is always in **seconds** (1–86399). For example, 60 is one
minute, 300 is five minutes, 900 is fifteen minutes and 3600 is one hour.
Use a different name for each concurrent named timer.

### Control an existing timer

Use the exact, case-sensitive timer name displayed on the touchscreen in
`text`; for an automatically named timer use its displayed name as well.
For example, add one minute to Pasta:

```yaml
action: mqtt.publish
data:
  topic: "tactula/a1b2c3/extensions/advanced-timers/set"
  retain: false
  payload: >-
    {{ {"action":"add_minute","text":"Pasta",
        "sent_at":as_timestamp(now()) | int} | to_json }}
```

Replace `add_minute` with any of these supported actions:

| Action | Effect | Fields besides `action` and `sent_at` |
| --- | --- | --- |
| `start` | Start a new independent countdown | `number` (seconds), optional `text` (name) |
| `pause` | Pause a running timer | `text` |
| `resume` | Resume a paused timer | `text` |
| `add_minute` | Extend a timer by 60 seconds, within the duration limit | `text` |
| `restart` | Restart at its original duration | `text` |
| `cancel` | Cancel and clear its slot | `text` |

No numeric timer ID is needed. Names are limited to 48 UTF-8 bytes. A named
start will not overwrite an existing timer; ambiguous names are refused.
Six occupied slots prevent further starts, including completed timers that
have not been cleared. All commands use the same local timer state as the
touchscreen, even when the timer page is not visible.

### Other MQTT clients

Send a JSON object to the same topic with retain disabled, for example from a
POSIX shell with Mosquitto clients installed (substitute your broker and ID,
and use your broker's configured authentication options):

```sh
mosquitto_pub -h YOUR_BROKER -t 'tactula/a1b2c3/extensions/advanced-timers/set' \
  -m "$(printf '{"action":"start","text":"Pasta","number":600,"sent_at":%s}' "$(date +%s)")"
```

### Troubleshooting

- Ensure the target is online and MQTT timer control is enabled.
- Publish non-retained commands and generate a fresh Unix timestamp in
  seconds (`sent_at`) for every command. The device requires a synchronised
  clock and rejects requests 15 seconds old or more than five seconds ahead.
- Double-check the six-character transport ID and the exact timer name.
- On compatible firmware/module builds, the Tactula HA integration receives live timer state. Older builds have no state topic. Legacy commands have no acknowledgement; the integration's scoped commands receive correlated results. The optional Home
  Assistant Timer widget and HA `timer.*` helpers are separate.


## Global timer controls

On supported firmware, **Show active timers in top bar** is enabled by default.
With the dashboard header visible, a compact stopwatch indicator shows the soonest running
timer and the number of additional running or paused timers. If only paused
timers remain, it shows a pause marker. Tap it to open the regular timer manager
in a themed popup from any dashboard page, even if the page has no timer widget.
The popup supports presets, custom timers, pause/resume, restart and cancel.
The indicator hides once there are no running or paused timers. Disable it in
Advanced Timers settings if you prefer the widget only. Existing dashboard lock,
system screens, night screen-off and modal guards apply.

### Optional Home Assistant integration state

On firmware with `TACTULA_CAP_MQTT_STATE`, the running module publishes non-retained snapshots at `tactula/<transport-id>/extensions/advanced-timers/state`. Each record is a local run (id), name, state (running/paused/finished), remaining seconds (value) total seconds (total) and original duration (original). The enabled field reflects Allow MQTT timer control. No state is retained following a reboot; clients must expire it on missing heartbeats. Install [the Tactula HA integration](https://github.com/MrSleeps/tactula-home-assistant-integration) for voice and automation control. Legacy commands remain unchanged.

The integration can additionally address a current run using the decimal instance nonce and numeric run ID as `instance:request:id` in text: pause_id, resume_id, cancel_id, restart_id, finish_id, add_seconds_id and subtract_seconds_id. The latter two take number in seconds (1–86399). A restart creates a new run identity; IDs are scoped to a running instance of the module, not persisted. The new `start_id` action uses `instance:request:name` in text and duration in number. The instance nonce comes from the state message; stale scoped commands are rejected after a reload. Existing name-based MQTT actions remain unchanged.

Request is a fresh 32-character lowercase hexadecimal correlation token. The next snapshots report `ack`, `ack_ok` and `ack_id` (run ID, zero when unavailable). Send only one scoped command at a time per device; the latest acknowledgement replaces the previous one. Do not retry on timeout without checking state.

### Shared room/global timers (3.3+)

On firmware with the corrected MQTT state SDK, Advanced Timers offers **Default timer scope** (local, room, global), **Primary display for Home Assistant room**, and **Display shared room and global timers**. Presets use the selected default. In the custom timer editor, tap the scope next to the time to cycle through scopes before starting. Old MQTT name-based starts remain local; scoped MQTT actions start_local_id, start_room_id and start_global_id accept the same instance:request:name format as start_id.

Assign Tactula devices to Home Assistant areas and install the matching Tactula HA integration. Select one primary display if multiple Tactulas are in an area. A room timer is mirrored to displays in the same area, global timers to participating displays regardless of area, and local timers are not mirrored. The origin owns the countdown and is the only device to issue its configured completion notification; mirrored cards are read-only copies except for forwarded controls. A mirror cannot complete audibly or create its own timer. Shared cards and the header indicator include up to six remote records (next active records first). Controls are forwarded through HA and reflected by the next state, not applied optimistically. On disconnection, mirrors expire and local timers continue.

External Assist satellites must be selected in the integration options, with the same HA area as the primary display. An existing native timer-list entity on a satellite is not replaced automatically. Native Assist routing has been exercised on the Waveshare 7B with a techo5 Echo Dot; validate each other satellite and area configuration before relying on it. For explicit scope use the custom timer editor or the integration's start_timer action; native voice start uses the owning display's configured default. The phrase "global timer" is not a new built-in HA intent.
