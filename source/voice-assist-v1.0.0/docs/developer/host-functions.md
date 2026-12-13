# Direct host functions

All function signatures, field layouts and callback types are in [tactula_module_sdk.h](../../sdk/include/tactula_module_sdk.h). These functions are separate from exchange operations. Check `api->size` with offsetof + sizeof(member) and check the pointer before using appended members. No API pointer is valid after an ordinary callback returns.

## Basic and rendering functions

| Functions | Contract |
| --- | --- |
| register_widget, read_sensor, publish_text | Original simple widget interface; prefer exchange registration and data operations for new multi-widget modules. |
| exchange_call | Host-owned request/response interface; see exchange reference. |
| bind_click | Bind numeric action ID to current render child in CREATE/REPAINT; host handles dispatch. |
| theme_get | Fill a theme snapshot (initialise size); semantic palette and modern/glass/day flags. |
| theme_colour | Map an RGB colour through the shared theme. |
| theme_font, theme_icon | Borrow shared font/glyph objects; theme_icon returns codepoint through output pointer. No freeing or retained pointers across render rebuilds. |
| image_set_rgb565 | Copy pixels into host-owned LVGL image on current render surface; NULL clears. Host releases on image deletion or stop. |

Image limits: up to 16 image objects and 512 KiB of image pixels per module, at most 153600 pixels per image. Do not use a raw image descriptor backed by module memory.

## Asynchronous I/O

| Functions | Contract |
| --- | --- |
| camera_request(entity,w,h), camera_poll(pixels,capacity) | HA camera snapshot; RGB565 output, capacity in pixels. Dimensions bounded to 480×320. |
| jpeg_decode(bytes,length,w,h) | Copy JPEG input (max 512 KiB) for async decode; shares camera/artwork slot, poll via camera_poll. |
| http_get(url), http_poll(bytes,capacity,length) | Bounded LAN HTTP GET, plain HTTP, known length up to 32 KiB, no redirects. Capacity in bytes. |
| tls_exchange(host,port,ca_pem,allow_unverified,request,request_length,response_length), tls_poll | One-shot exact-size TLS response (max 512 KiB, request max 4 KiB). Not a persistent stream. |
| stream_open/status/write/read/close | One persistent TLS stream per module, bounded buffers (8 KiB RX, 4 KiB TX), two workers globally. Handle backpressure and reconnect yourself. |
| mqtt_open/status/subscribe/publish/poll/close | Host-owned MQTT session. Positive ID or -1 from open; status 0 connecting, 1 online, -1 offline. Poll copies topic/payload and length. |

Start jobs only in normal module callbacks. Poll returns 0 pending/empty, 1 copied, -1 error, -2 insufficient capacity where documented. Retry with sufficient buffer rather than discarding valid data. Jobs own copied input and never call general module code from the worker. Release owned session references on STOP. MQTT supports two sessions per module/four workers globally, four-slot send/receive queues, eight reconnect subscriptions, topics up to 192 bytes and payloads up to 32 KiB. QoS 0 queue acceptance is not delivery confirmation.

Supply a CA PEM for TLS and keep allow_unverified=0. Explicit unverified mode forfeits peer authentication and must not be used for official internet downloads or sensitive credentials. Prefer the existing HA host operations for HA data and services; never embed personal credentials in source or release artifacts.

## Voice provider (Waveshare 7B only)

These hooks are for the dedicated voice-assist provider, not general module audio. Firmware checks the provider identity and board. Guition P4 has no supported audio backend despite using the same architecture.

| Function | Use |
| --- | --- |
| wake_model_read | START/ACTION: query size with NULL/0, then copy uploaded model and settings (cutoff, window, step ms, arena). MODEL_VALIDATE sees candidate upload. |
| wake_listen | Start/stop explicit module listening; stopping joins worker. |
| wake_frame | AUDIO: copy 60 ms mono 16 kHz PCM, return sample count/0/-1; reset streaming state on epoch change. |
| wake_detected | AUDIO: hand off matching epoch to host Assist. |
| wake_preference | Read persisted enable preference; START/TICK/ACTION. |
| wake_set_enabled | ACTION only, persist enable state. |
| wake_validation_result | MODEL_VALIDATE: report 1 valid or 0 invalid. |
| wake_worker_register | START: one PCM-only inference callback; returns 1 detection, 0 no detection, negative error. Borrowed PCM valid only for call. No UI, FS or host API in worker. |
| session_register | START: register a conversation callback; joined before unload. |
| voice_settings_register | START: register preferences callback (op 0 load, 1 commit, 2/3 optional capability probes with no mutation). |

The session receives a size-tagged `tactula_session_api` and `tactula_session_config` snapshot. Only the session task may call session functions. Functions cover cancellation, sleep, event/report, audio start/stop/capture/pop/floor, playback queue/push/flush, cues, authenticated HA WebSocket, HA-relative HTTP and optional MQTT reply publishing. WebSocket events: 1 connected, 2 disconnected, 3 text, 4 error; callbacks run synchronously inside ws_poll. Check size for optional mqtt_identifier, external_reply, announcement_text and publish_reply fields. The voice module owns conversation/VAD/model policy; firmware owns hardware and transport. Playback-only announcements must never start STT or wake/end cues. Release cue PSRAM when finished; join registered workers before freeing model state. See Voice Assist source for the complete provider.

## Runtime imports

Direct C/C++ and LVGL imports are limited to symbols exported by the firmware. [Runtime import inventory](runtime-imports.md) records the names present in the audited source, some guarded by architecture/configuration. Always audit against the actual selected firmware; a listed name is not a promise of availability on every board or a stable API. Prefer the typed SDK callbacks over private runtime details.
