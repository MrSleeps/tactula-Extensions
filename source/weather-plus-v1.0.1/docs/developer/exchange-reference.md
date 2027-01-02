# Exchange operation reference (ABI 1)

Call `api->exchange_call(TACTULA_X_<NAME>)` after filling the host-owned `*api->exchange`. The names below omit that prefix. All buffers are fixed size in [the SDK header](../../sdk/include/tactula_module_sdk.h). Set only the required fields, reset reused fields before each call, and copy results before reusing the exchange. Most operations return 0 on success and -1 on error, but read/poll operations have distinct conventions. IDs 8 and 9 are unused in the exchange enum.

## Registration, data and configuration

| ID / operation | When | Inputs → outputs |
| --- | --- | --- |
| 1 REGISTER | START | module, widget, title, icon, width/height (1–4 grid cells), has_progress; registers a widget. |
| 2 SUBSCRIBE | START | entity: valid HA entity ID; adds a cached subscription. |
| 3 READ | callback | entity: previously subscribed; value and unit on success, -1 unavailable. |
| 4 PUBLISH | callback | widget, value, secondary_title, secondary, progress (-1 or 0–100). |
| 5 SETTING | START | entity: HA integration, title: picker label, width: max 1–4 selected devices. |
| 6 SELECTION | callback | selection_index → selection; -1 if out of range. |
| 7 PUBLISH_SELECTED | callback | selection, widget, value, secondary_title, secondary, progress; publish for a selected device. |
| 15 MENU | START | entity: deck/configuration/device/homeassistant/media; title: menu label. |
| 16 FIELD | START | widget: unique key, title: label, entity: field kind, value: default, secondary: options/domain, width/height: bounds, has_progress: per-device flag. |
| 17 FIELD_READ | callback | widget: field key, selection: per-device scope if needed → value. |
| 18 CARD | START | widget: card key, title: heading, value: description; following fields belong to this card. |
| 19 LIVE | WEB_STATUS | module: card, widget: key, title: label, value, entity: kind, secondary: detail, progress. |
| 20 WEB_ACTION | WEB_ACTION | progress=1 reports success; other values report failure. |
| 21 CONNECTION | TICK | selection, title, entity: connected/pending/error/neutral, value, secondary: detail. |
| 22 WIDGET_OPTION | START | widget: registered widget, entity: option key, title, secondary: pipe-separated allowed values or @color, value: default. |
| 23 WIDGET_OPTION_READ | RENDER/ACTION | entity: option key → value for current widget. |
| 58 WIDGET_ENTITY_LIST | START | after SETTING_ENTITY and REGISTER; widget: registered widget key, entity: list option-key prefix (1–30 characters), title: label, width: maximum 1–8 entries. Domain inherited from the module. |
| 59 WIDGET_ENTITY_AT | RENDER/ACTION | entity: list prefix, selection_index: slot (0–limit-1) → value: validated entity ID or empty. Returns 0, or -1 for invalid/unsupported use. |
| 24 NOTIFICATION | TICK/ACTION | widget: notification key, title, value: message, secondary: optional continuation, entity: info/warning/error, has_progress: persistent. |

FIELD kinds: text, password, camera, ha_entity, weather_entity, number, checkbox (0/1), select (pipe-separated options), color and action. For ha_entity use secondary=domain, default empty or matching ID. The host persists validated values separately from ELF files. A password field is omitted from the ordinary status values; do not assume encrypted storage. Limits: 16 fields, eight cards, 32 widget options, 48 live rows, eight connection rows. Read per-device fields using an allowed selection. Action fields invoke WEB_ACTION; inspect the current widget/key and report with operation 20. See Bambu/Voice source for advanced portal assets; generic fields are the preferred portable approach.

From firmware 3.1.0, a native widget can register one ordered Home Assistant entity list instead of its single-entity picker. Probe `TACTULA_CAP_WIDGET_ENTITY_LIST` via DEVICE_INFO/capabilities. The designer stores the ordered selections as string options with keys prefix0 to prefix7, subject to the existing 63-character value and 512-byte total widget-option limits. Reserve these keys for the list. Each widget has its own list; it is not automatically subscribed to HA state. Use an authenticated host API that accepts explicit entity IDs, and treat missing cached state as unavailable whenever cached state is required. See Cameras for an example.

## Rendering, device information and actions

| ID / operation | When | Inputs → outputs |
| --- | --- | --- |
| 10 RENDER_REGISTER | START | widget: registered key; stateless renderer. |
| 11 RENDER_DONE | RENDER | acknowledge completed frame. |
| 12 RENDER_PERSISTENT | START | widget: registered key; persistent renderer. |
| 13 RENDER_INTERVAL | START | widget, width: 50–1000 ms or 0. |
| 25 TOGGLE_RENDER | RENDER | title, entity: light/switch, progress: -1/0/1; width: optional action ID on create. |
| 26 DEVICE_INFO | any | entity: display → width/height pixels; internal_ram or psram → width free bytes, height largest block, has_progress total, selection_index minimum free; capabilities → width bitmask; date_format → value format and width flag. |
| 27 TIME | callback | entity: local, utc or signed minute offset -720..840 → width hour, height minute, progress second, has_progress ms, selection_index weekday (Sun=0), value date, secondary time, unit 12/24. -1 unsynchronised. |
| 28 DRAW_BEGIN | RENDER | begin vector frame on current surface. |
| 29 DRAW_ADD | RENDER | entity: line/rect/text, secondary: x1,y1,x2,y2 inclusive local coordinates, width RGB, height line width/rect radius/font px, progress opacity 0–255, value text. |
| 30 DRAW_END | RENDER | commit copied vector frame. Maximum 96 commands. |
| 33 BIND_ARC | CREATE/REPAINT | width: child index, height: action base (1..UINT32_MAX-1000); host binds release. |
| 34 ARC_DRAG | RENDER | selection_index: primary 0 or secondary 1 → has_progress dragging, progress 0..1000. |
| 35 DETAIL_REGISTER | START | widget: persistent renderer, value: optional JSON object of string options; requires SETTING_ENTITY. |
| 36 DETAIL_CONTEXT | RENDER/ACTION | 0 inside detail surface, -1 otherwise. Reserve top-right 44px (64px large) for host close button. |
| 55 DETAIL_OPEN | RENDER/ACTION | widget: own registered persistent renderer key. RENDER probes eligibility; ACTION requests opening the existing detail modal after the module returns. |
| 14 HA_SERVICE | ACTION/WEB_ACTION | module: HA domain, widget: service, entity: target ID, value: service JSON. |
| 37 HA_SERVICE_DEFERRED | ACTION | same as 14, width: delay 1–1000 ms; coalesces unsent same target/service calls. |
| 38 HA_SERVICE_SUPERSEDE | ACTION | same as 14, secondary: deferred service to supersede atomically. |
| 39 HA_SERVICE_REFRESH | ACTION | same as 14, width: optional delay 0–1000 ms, secondary: optional superseded service, height: refresh delay 5000–30000 ms; selected entity/domain must match. |

No service calls are replayed on disconnect. Supersede does not cancel already transmitted calls. Detail surfaces restrict service target to the source entity/domain and retain source tile PIN checks. A single provider per domain can register a detail view; no automatic sensor-to-thermostat mapping.

DETAIL_OPEN is the opt-in path for a module widget button to open another persistent renderer from the same module, independently of the domain detail provider. Probe with operation 55 in RENDER; only show the control if it returns 0. Call it with the target widget key in ACTION. The host inherits the source tile selection, rejects nested modals and rechecks source visibility and PIN. The detail renderer detects its context with operation 36; do not retain LVGL pointers when the modal closes. No arbitrary entity, module, or modal size can be supplied. The source entity must be configured in the module. Older hosts return -1; keep the existing non-modal experience. Music Assistant has a narrowly scoped exception allowing its own library to send music_assistant.play_media to the inherited media_player entity only.

## Home Assistant entity data and media

| ID / operation | When | Inputs → outputs |
| --- | --- | --- |
| 31 SETTING_ENTITY | START | entity: domain, title: picker label, width: 1–16 selections. |
| 48 ENTITY_POLICY | START after 31/FIELD | widget: optional global ha_entity default field key; entity: optional required array attribute for discovery. |
| 49 HA_ATTRIBUTE_REGISTER | START | widget: attribute, entity: optional array object member, width: 0 scalar/1 array, progress: optional UTF-8 limit 1–512 (default 128). |
| 50 HA_ATTRIBUTE_READ | RENDER | same projection, selection_index: 0–49 → value up to 128 bytes, height row count. |
| 51 HA_ATTRIBUTE_READ_CHUNK | RENDER | same plus progress: byte offset → value next complete UTF-8 chunk, progress total bytes, height count. |
| 64 HA_CALENDAR_EVENTS | RENDER | selected calendar only; width/height = start/exclusive end local YYYYMMDD (max 42 days); selection_index 0–47 → event fields and cache flags below. |
| 32 HA_STATE | RENDER/ACTION | entity: selected ID → value state, title friendly name, unit, width revision; climate extras below. |
| 40 HA_MEDIA_ATTRIBUTE | RENDER/ACTION | selected entity and selection match; widget: title/artist/album/app/source/source_at/picture/playback; source_at uses selection_index. |
| 41 HA_MEDIA_ARTWORK | RENDER | selected entity, width/height 1–320; async artwork, poll with camera_poll. |
| 45 MEDIA_OUTPUT_AT | RENDER | media-player popup only; selection_index → value entity ID, title friendly name. |
| 46 MEDIA_OUTPUT_SELECT | ACTION | same index; changes popup target, not playback transfer; host rechecks access. |
| 42 HA_WEATHER_ATTRIBUTE | RENDER/ACTION | selected weather entity, widget: attribute → value numeric text, unit, width revision. |
| 43 HA_WEATHER_FORECAST | RENDER | selected entity, widget hourly/daily, selection_index 0–7 → point fields below. |
| 44 WEATHER_ARTWORK | RENDER | selection_index child, icon condition, width 16–64 px, has_progress animation, height RGB+1 (0 legacy white). |
| 47 HA_NEWS_ENTRY | RENDER | legacy news accessor, selection_index 0–9 → value title, secondary summary, secondary_title published, width count. |

HA_STATE returns 0 ready, 1 waiting, -1 unavailable. Climate extras: secondary is comma-separated temperature,current_temperature,target_temp_low,target_temp_high,min_temp,max_temp,target_temp_step (nan absent); secondary_title HVAC action, icon comma-separated HVAC modes. HA_MEDIA_ATTRIBUTE text returns in value; oversized text fails. Playback: secondary position,duration; value volume,mute,shuffle; progress features; width revision; height age ms; title repeat mode. Weather attribute selectors: temperature, apparent_temperature, humidity, wind_speed, wind_gust_speed, pressure, visibility, uv_index, dew_point, precipitation_probability, wind_bearing. Forecast points: title ISO datetime, icon condition, value temperature, secondary low, secondary_title rain probability, unit temperature unit. Forecast numbers rounded. Forecast/attribute reads: 1 value, 0 loading, -1 unavailable, -2 end (legacy news lacks loading). Artwork may be unavailable; use a static icon fallback.

For new modules use generic attribute projections rather than the legacy news accessor. Up to four projections per module, 32 globally, cached in PSRAM for selected entities only. Host owns bounded HA template subscriptions and fallback snapshots. No raw JSON, arbitrary templates or network requests in RENDER. Older hosts have smaller projection limits or lack chunk reads. Probe operations and use a compatible minimum firmware. See News source for the complete default-field/projection pattern.

## Example: thermostat service

During ACTION with a selected climate entity, copy selection into entity, set module to climate, widget to set_temperature, value to {"temperature":21}, width to 700, then call HA_SERVICE_DEFERRED. Handle nonzero return. Never assume queue success means the device has changed temperature.

Calendar events: 1=row, 0=loading, -1=unavailable, -2=end (including empty). On 1/-2, width=row count and height=flags (1=stale, 2=incomplete). On 1, title=start, secondary_title=end (exclusive), value=summary, secondary=location. Timestamps are device-local ISO date-times; all-day events are dates only. The firmware uses a bounded asynchronous authenticated calendar GET; credentials and raw response are never exposed. Probe TACTULA_CAP_CALENDAR in DEVICE_INFO before registering.
