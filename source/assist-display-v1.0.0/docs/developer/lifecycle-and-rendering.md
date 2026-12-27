# Lifecycle, memory and rendering

## Events

| Event | ID | Purpose |
| --- | ---: | --- |
| START | 1 | Register widgets, options, subscriptions, settings and providers. Allocate module-owned state. |
| TICK | 2 | Cooperative periodic work, roughly once a second. Read cached data, publish values, poll jobs. |
| STOP | 3 | Release owned memory and resources. Stop/join explicitly registered voice workers before freeing their state. |
| RENDER | 4 | Paint a host-owned surface synchronously using the current widget, selection, dimensions and phase. |
| ACTION | 5 | Process a host-dispatched numeric widget action. |
| WEB_STATUS | 6 | Produce the live fields for the module's configuration page. |
| WEB_ACTION | 7 | Handle a registered web action and report success. |
| AUDIO | 8 | Voice-provider-specific audio processing. |
| MODEL_VALIDATE | 9 | Voice-provider-specific candidate model validation. |

Use the `TACTULA_NATIVE_` prefix for the event constants. Ordinary lifecycle invocations are serialised on the firmware loop. Only registered voice callbacks have a separate worker contract. Never retain host API, exchange, borrowed text, render parent or child pointers after invocation. Avoid sleeps, blocking network requests and long CPU work in UI callbacks.

## Limits and lifetime

V3 supports eight installed/active native modules, up to 16 widgets and 16 explicit subscriptions per module, and packaged ELFs up to 512 KiB. The loader also requires executable relocation memory and PSRAM headroom (at least twice the input ELF size plus the host reserve). These are limits, not guarantees of performance. Inspect free and largest free memory blocks via DEVICE_INFO. Memory readings are system-wide, not per-module.

Use bounded buffers and free your allocations on STOP. Host-owned jobs copy inputs and can finish independently after unload; no module pointers are passed into general network workers. Do not use arbitrary FreeRTOS threads, retained LVGL callbacks, timers, module-backed image descriptors or exception unwinding. The limited runtime import table is not a full Arduino/ESP-IDF environment. Keep module state bounded and avoid repeated allocation on every frame.

## Text widgets

REGISTER declares module/widget IDs, title, icon and default grid dimensions (1–4 each). PUBLISH updates value, secondary label/value and progress (-1 unknown, 0–100). The host renders the result. Use PUBLISH_SELECTED when values differ by selected device or entity.

## Custom rendering

After REGISTER on START, opt in with RENDER_REGISTER (stateless repaint) or RENDER_PERSISTENT. The host supplies an LVGL parent, dimensions and render_phase. The exchange provides widget and selection. Use only the firmware's exported LVGL functions.

| Phase | Meaning |
| --- | --- |
| REPAINT (0) | Host clears previous children; recreate them. |
| CREATE (1) | Persistent surface is new or selection changed; create children and bind actions. |
| UPDATE (2) | Resolve existing children and update contents. |
| RESIZE (3) | Resolve existing children and recalculate positions/sizes. |
| FRAME (4) | Optional periodic update for visible active-page widgets. |

Always acknowledge a completed render using RENDER_DONE. If rendering fails or the module unloads, the host invalidates/removes the surface. Never save LVGL pointers across calls. Resolve children from the current parent using `lv_obj_get_child`; use copied label text (`lv_label_set_text`), not module-backed static text. Read the current theme and dimensions rather than assuming a display size. The host owns backgrounds, clipping and dashboard rebuilds.

RENDER_INTERVAL sets a persistent widget's frame interval at START (50–1000 ms, 0 disables). It is cooperative and not a guaranteed frame rate. Avoid 50 ms updates unless necessary. The vector BEGIN/ADD/END operations provide a host-owned surface for up to 96 line/rect/text commands, useful for clocks.

## Interactivity

`bind_click(child, action_id)` binds a host-owned callback during CREATE/REPAINT. ACTION provides the numeric action_id, selected widget/entity and surface context; the host checks active page and PIN permissions. BIND_ARC binds a slider or arc with a base action ID and dispatches base + final value (0–1000) on release; lost presses cancel. Read ARC_DRAG to preview a target without sending intermediate commands.

Use HA_SERVICE from ACTION or WEB_ACTION, not RENDER. Use deferred/supersede/refresh variants when appropriate. A queued command is not an acknowledgement that the remote entity changed.

## Recovery and testing

Stop a module before manual debugging where possible. Replacements preserve saved settings and roll back on failed restart. Autostart recovery suppresses automatic loading after startup faults; diagnose and correct the module before re-enabling it. Test page changes, selection changes, resize, repeated start/stop, autostart, replacement and uninstall. Avoid keeping module settings or device IDs in static global buffers when a single instance has several widgets.
