# Assist Display

Show a soft, animated orb on Tactula when a separate Home Assistant Assist satellite
is listening, processing or responding. The screen returns to the previous dashboard
when the conversation finishes. No Tactula microphone, speaker, wake word, audio
backend or Voice Assist module is required.

**Compatibility:** requires Tactula 3.3 and the matching module. The manifest initially declares Guition P4 and Waveshare 7B only. S3 is not offered until its animation performance is verified. The Waveshare 7B has been exercised with an Echo Dot; other hardware and caption paths require validation. Install a signed compatible build when available in Extensions > Discover.

## Setup

1. Install and start Assist Display in Extensions Manager. Connect Tactula to Home
   Assistant using its normal Home Assistant settings, if not already connected.
2. Open **Configuration → Assist Display** in the Tactula web portal.
3. Under **Pair Assist satellite**, choose your satellite (for example, Jeeves Bedroom
   Echo Assist). If it isn't listed, select **Refresh Home Assistant entities**.
4. Choose optional **Last heard** and **Last reply** sensor entities if your
   satellite exposes them. Enable **Show conversation captions** only if wanted.
   Captions are off by default.
5. Select **Save settings**. The connection status should show **Paired - idle**.
   No Companion, custom Home Assistant integration, MQTT broker or automation is
   needed for this pairing. Repeat on any other Tactula that should mirror it.

To unpair, choose **Not configured** for the satellite and save.
Direct pairing uses the existing authenticated HA WebSocket entity cache; it works
when the browser is closed and reconnects automatically. Unknown/unavailable
states and disconnection clear the orb. Captions are optional sensor state changes
only; initial sensor values, duplicate states, and text over 128 UTF-8 bytes are
not displayed. If a sensor updates after the conversation has returned to idle,
that text is not shown. HA may independently retain entity history.

### Optional MQTT alternative

Leave the satellite unpaired and import the [states-only blueprint](home-assistant/assist-display.yaml)
in Home Assistant. Select the satellite and six-character Tactula MQTT device suffix
(for example, `abcdef` from `tactula_abcdef`). For sensor captions, import the
[states and captions blueprint](home-assistant/assist-display-captions.yaml) instead.
Use one forwarding automation per display. MQTT is ignored while directly paired;
turn off any old forwarding automation if you no longer need it.
Actual external speaker playback may outlast the satellite's reported responding phase.

## Visuals and behaviour

- Listening is blue, thinking violet, speaking golden yellow (configurable).
- No status text by default. Hide the listening phase separately if desired.
- Active phases animate locally, not from an audio stream.
- Night brightness and sleeping/off screens are respected; the orb never wakes the display.
- A visible photo frame can show the orb over its current image with recent compatible firmware. Photo rotation waits until the orb closes; tapping the orb returns to the slideshow.
- Tap to dismiss the current overlay. It will return for a new conversation.
- The animation does not appear over locked, system, update or editing screens. Photo frame entry or compositor transitions must finish before the orb can appear.
- Normal dashboard layout, settings and navigation are preserved.
- If a disconnect loses the idle update, the orb expires 20 seconds after the last phase update.
  The optional MQTT blueprint refreshes an active phase every five seconds; direct pairing does not need a heartbeat.

## MQTT protocol

Topic: `tactula/<device-suffix>/extensions/assist-display/set`.

Send a non-retained JSON object with `action` and `sent_at` (current Unix seconds).
Accepted actions: `orb-listening`, `orb-thinking`, `orb-speaking`, `orb-idle`.
Optional `orb-heard` and `orb-reply` carry `text` (at most 128 UTF-8 bytes), only
while active and with captions enabled. Do not retain or replay messages.
Captions live in device RAM and are cleared at idle, expiry or when disabled; Home
Assistant may keep automation traces and sensor history. The caption blueprint bounds
ASCII text to 128 characters and non-ASCII text to 32 characters for UTF-8 safety.
Identical sensor state updates may not fire a new caption event.

Use Home Assistant Tools > Actions, while the module is running and unpaired, to test a harmless
visual-only state:

```yaml
action: mqtt.publish
data:
  topic: tactula/abcdef/extensions/assist-display/set
  retain: false
  payload: "{{ {'action':'orb-thinking','sent_at':as_timestamp(now()) | int} | to_json }}"
```

Send `orb-idle` to dismiss it. No sound or microphones are activated.
