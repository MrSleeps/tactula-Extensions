# Voice Assist

Turn a Waveshare Tactula into a Home Assistant voice satellite using its built-in microphones and speaker.

**Works on:** Waveshare ESP32-P4-WIFI6-Touch-LCD-7B only. Not supported on Guition S3 or Guition P4 (Big Boy).  
**Requires:** A working Home Assistant connection and an Assist pipeline with speech-to-text, a conversation agent and text-to-speech.

## First conversation

1. Install and start Voice Assist in Extensions Manager.
2. Open the Voice page in Tactula's web interface. Check that your preferred Home Assistant Assist pipeline works.
3. Use Start conversation to test a command before configuring a wake word.
4. Assign the Tactula MQTT device to an area in Home Assistant for room-aware commands such as "turn on the lights".

## Local wake word

Upload a compatible microWakeWord v2 TFLite model. Use the sliding window, feature step and tensor arena values from that model's manifest. Enable local wake word and click Save voice. The listener can start automatically after reboot. Audio is processed locally for wake detection; the Assist conversation begins after detection.

If the TV triggers the assistant, increase the detection threshold. If real commands are missed, reduce it carefully and check the microphone diagnostics. Disable listening and save before replacing a model or changing its window, step or arena.

Under Microphone input, adjust hardware gain, digital boost and microphone source. Increase gain gradually; digital boost also increases background noise. Compare the input levels and avoid clipping.

## Replies and sounds

Single Command listens for one request and returns to wake-word listening. Continuous allows follow-up questions using the internal speaker. Choose a bell, beep or silence for wake and ending sounds.

The Internal speaker switch controls spoken replies. With it off, replies are published to MQTT for Home Assistant to speak on a speaker such as Sonos. You must configure the Home Assistant automation; Tactula does not select an external player itself. External replies require Single Command. Wake and end sounds stay local.

The Microphone switch stops capture and wake listening. This is a software mute, not a physical disconnect.

## MQTT integration

The running extension exposes voice controls via MQTT discovery. External spoken replies are non-retained messages on `tactula/<device-suffix>/voice/reply`. Subscribe to that topic in Home Assistant and pass its text to your chosen TTS service.

For announcements, send a non-retained JSON message to `tactula/<device-suffix>/voice/speak` containing `text` (1–1024 UTF-8 bytes) and `sent_at` (current Unix seconds). The extension can hold one pending announcement while busy for up to 60 seconds. Stale or busy requests may be dropped; there is no persistent queue. Never route reply messages back into the speak topic.

## Troubleshooting

If Voice is missing, check that you have a Waveshare 7B and the module is running. If Assist fails, test your HA pipeline separately. If wake detection fails, check the model, microphone switch and diagnostics. If external replies are silent, check MQTT and your Home Assistant TTS automation.
