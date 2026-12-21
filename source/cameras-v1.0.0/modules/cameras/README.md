# Cameras (development)

A lightweight Home Assistant camera viewer for Tactula v3. It uses the
existing authenticated HA camera proxy and host JPEG decoder. It does not
include Frigate-specific APIs, event history, camera controls or video
streaming. Frigate camera entities are usable as ordinary HA cameras.

## First development slice

- Select HA `camera.*` entities directly in the page designer for ordinary
  Camera widgets.
- Native persistent Camera tiles; tap anywhere on a single-camera tile to
  open the firmware-owned expanded view. The camera name stays above the
  preview; loading, failure and stale-image messages appear only when relevant.
- A separate Camera cycle widget rotates through up to eight cameras chosen
  directly in that widget's properties. Add, remove and reorder cameras;
  each widget has its own list, cursor and dwell interval (5, 10, 15, 30 or
  60 seconds, default 10 seconds). No separate extension settings menu.
- Tap a cycle tile to advance to the next camera. Its title identifies the
  current camera and list position. The dwell starts with its first picture;
  failures and excessively slow sources are skipped. The module attempts
  to preload the next camera one second before the switch. A ready frame
  replaces the old picture in the same render callback; if the prefetch is
  still pending, the previous slide can remain visible for up to two extra
  seconds before the request becomes the foreground load. Manual skips
  never wait for that grace period. A result is used only for its intended
  camera, widget generation and resolution.
- The cycle uses the new generic widget entity-list SDK. Cycle-only cameras
  need not have individual dashboard tiles; when cached HA state/name is
  unavailable, the explicitly configured entity ID is used with the
  authenticated camera snapshot API. Normal Camera tiles still use their
  individual selection. Tapping the cycle widget advances rather than
  opening the entity-bound host detail modal.
- JPEG snapshots are refreshed only from visible FRAME callbacks. Normal
  previews refresh no more often than every five seconds and expanded views
  every two seconds; shared network/job contention may make it slower.
- One host capture/decode job at a time, shared by every Cameras surface.
  At most one completed speculative image is retained across all cycle
  widgets (up to 480 x 270 RGB565, about 253 KiB of extra PSRAM); ordinary
  refreshes/detail requests take priority when scheduling. Prefetch uses
  the usual memory headroom checks and is best-effort when busy or low on
  memory. A completed prefetch expires after six seconds or when its widget
  disappears, changes its next camera or resizes. Abandoned jobs are drained
  by TICK, with no new hidden-page fetches. Images are copied by the host,
  not retained as LVGL descriptors backed by module memory.
- Both dashboard and expanded views request snapshots up to 480 x 270
  pixels, sized for the widget. Dashboard previews share the host's 512 KiB
  image budget while reserving 480 x 270 for an expanded view. Small widgets
  use only the resolution they need; four large previews receive 240 x 135
  each. The host enforces its image limits independently.
- Images fit the widget's content area, using uniform LVGL scaling when
  the display is larger than the decoded preview. No larger temporary
  module-side framebuffer is allocated. The existing host decoder still
  centre-crops JPEGs to 16:9, so non-16:9 sources can lose their edges.
- Unavailable/off cameras clear their previous frame; transient failures
  retry after at least 15 seconds. Last successful images are labelled as
  older snapshots after 10 seconds and removed after 30 seconds.
- No new HA credentials, sockets, or camera-specific
  background task. The existing firmware camera proxy has its own JPEG size
  and format restrictions.

## Build and test

Use the existing native module development builder with module ID `cameras`
and the matching firmware SDK containing `TACTULA_CAP_WIDGET_ENTITY_LIST`.
Build each architecture separately:

```sh
python3 scripts/build-cameras.py --firmware /path/to/firmware
```

The original Camera widget remains available on older v3 firmware, but
Camera cycle is registered only when the new list capability is present.
Earlier development builds used a device-global camera list; select cameras
again in each widget after updating. The new list uses existing string
options, bounded by the existing 512-byte per-widget option limit.

The build script uses the firmware compile database, audits undefined imports
against the firmware export table and produces `build/native-cameras.elf`.

Host-side tests (mock SDK, not device builds):

```sh
g++ -std=c++17 -Wall -Wextra -Werror -Itests/cameras_mock -Isdk/include tests/cameras_test.cpp -o /tmp/cameras-test
/tmp/cameras-test
```

Validate on all three boards with real cameras: first selection/empty state,
repeated page changes, multiple cameras, opening/closing expanded views during
fetches, camera offline/recovery, high-resolution and non-JPEG cameras,
rotation/resize, repeated start/stop, and simultaneous use of other modules.
For Camera cycle, configure different lists in two widgets, confirm
the display order and chosen dwell, verify the one-second preload and slow
camera fallback, tap to skip with a pending/ready preload, remove/reorder a
camera, test an offline camera, and watch the cycle resume after leaving the page.
Monitor free/largest internal and PSRAM blocks before and after repeated fetches.
Do not publish until both native builds and hardware checks pass.

## Frigate reuse

`sdk/helpers/camera_snapshot.h` is provider-independent camera
entity validation, sizing and bounded refresh scheduling. The native Cameras
entry point uses the existing HA-specific camera transport. A future separately
installable Frigate module can reuse the shared scheduling/size primitives and
image lifecycle pattern while adding its own provider and detection/event UI.
