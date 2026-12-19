# Music Assistant development

## Current implementation

- Existing four-preset launcher using music_assistant.play_media (known-good playlist playback verified on Big Boy).
- Shared native Music player renderer, including artwork and controls, without registering a competing media_player detail provider.
- Stage 1 firmware-gated library browser: responsive sidebar or compact category menu, fixed toolbar, twelve compact scrollable rows, library-local configured player picker, search, favourites, recent ordering, pagination, queue viewing and play/add/next actions. Uses native LVGL and firmware theme colours/fonts. One bounded host-owned twelve-row page; searches retain their location and re-request on return.
- Browse music button on sufficiently large Music player widgets opens the same Library renderer inside the existing Tactula detail modal. The popup uses the source widget player (no separate output override), preserves the bounded library cache, and discards temporary keyboard/menu state when closed. No dedicated dashboard page is required.
- Separate asynchronous host-owned HA REST request with a 32 KiB PSRAM cap, twelve projected rows and one worker globally, started only by a library action. No library response travels through the live HA WebSocket. The worker refuses requests when memory is too low and rejects stale results after a HA reconnect or credential change.
- Canonical library artist and album rows open their albums/tracks respectively. Back restores the previous category, query, filters and offset (up to two nested levels); the explicit collection button plays/adds/queues the whole album or artist. Older hosts retain direct-play behavior.
- Collection detail uses one worker-local, on-demand Home Assistant `media_player/browse_media` WebSocket request; no subscription or change to the live HA socket. Whole responses exceeding the WebSocket library's 15 KiB cap fail gracefully; twelve rows are projected at a time.
- Library artwork is opportunistic: the host fetches HA-returned image/thumbnail URLs one at a time for visible rows, requests 64px from MA imageproxy, caps compressed responses at 96 KiB, and caches at most twelve 40×40 RGB565 covers (38,400 bytes plus bounded host LVGL copies). A missing/failed image leaves a music icon. No separate MA credentials or module-supplied URL.
- Config entry discovered on demand via a bounded Home Assistant template request, without changing the live entity registry/cache.

## Firmware dependency

The library SDK is implemented in [firmware PR #341](https://github.com/MrSleeps/ESP32-Touchscreen-bedroom/pull/341), branch `feat/v3-music-library-beta8` in the development firmware repository, `ESP32-Touchscreen-bedroom`. It replaces the stale firmware PR #323 and obsolete local patch, and is based on the tested beta.8 development main. The library implementation leaves the existing HA cache and worker limits unchanged. Explicit popup dispatch adds only a bounded request index and a surface flag to the native runtime. The standalone library and its search have been tested on Big Boy; popup has also been confirmed working on Big Boy; drill-down and thumbnails still need hardware validation.

For development, build firmware PR #341 for Big Boy (jc8012p4a1c), boot it without the Music Assistant extension and confirm stability. Then build this module from PR #78 against firmware SDK PR #341 for ESP32-P4. The build log should report `Music library SDK: enabled` and `Music popup SDK: enabled`. With a library-capable SDK that lacks operation 55, the standalone library remains available without the Browse music button. Without the updated SDK (including operation 54 and scroll exports), the module deliberately compiles only presets and the Music player.

The shared Music player and presets have been confirmed working on Big Boy against beta.8 main. Test the new library on Big Boy first, then both architectures before publishing. Keep the daily-use Waveshare on its current firmware. Do not publish a library-enabled binary until matching firmware is released, and set the correct minimum firmware.

## Remaining launch work

- Verify the new SDK and shared renderer compile and pass import audits on both architectures. Test all three boards.
- Validate the REST response envelope against actual firmware requests, on-demand integration discovery, timeouts, malformed or oversized replies, disconnect/reconnect, multiple widgets, STOP/restart and autostart.
- Validate per-item artwork and collection navigation on the board; add a fuller keyboard, expand provider/global search and filter the player picker to Music Assistant entities automatically.
- Improve queue editing, grouping, output transfer, playback result/error feedback and UI design.
- Test repeated browsing/playing under Spotify throttling and with known-good local music. Do not rely on queue acceptance as proof of playback.
- Confirm package size and signed compatibility metadata before publishing.
