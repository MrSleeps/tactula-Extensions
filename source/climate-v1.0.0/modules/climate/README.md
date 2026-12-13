# Climate

First native port of Tactula's inline climate thermostat. MIT; derived from the original firmware climate layout and control logic (including upstream TouchDeck attribution). Supports per-widget HA climate entity selection, up to 16 distinct entities, single/dual setpoints, min/max and step, current temperature, HVAC state/actions and supported mode buttons. Uses shared theme fonts and colours. Button and dial appearances adapt to tile size. Wide dials use compact vertical mode buttons, and the dial previews the target during dragging and sends one setpoint on release. Smaller tiles fall back to buttons. No module-owned LVGL callbacks.

Requires the companion host SDK operations 31–39 (firmware commit 2ebaccd or later). Build against that firmware's S3 compile database:

```bash
python3 scripts/build-climate.py --firmware /path/to/firmware
```

The output is build/native-climate.elf. The existing builder should package the ID footer and signed manifest before publication. For manual testing, install with ID climate if not packaged. The host allows four installed modules; free a test module slot before installing. Keep existing climate tiles in place until tested; add the new Climate controls widget and select a climate entity.

## Initial test scope

Verify Tado/other HA climate modes, current and target temperatures, step size, range setpoints, limits, mode changes, unavailable/HA reconnect, page changes and multiple tiles. Test both appearances and PIN-protected tile access. Temperature adjustments use the host's 700 ms trailing-edge service queue, coalescing rapid +/- taps and dial releases into the latest requested value. Accepted commands survive popup close. Optimistic values settle against the actual HA state. Dragging sends no intermediate service calls; press loss cancels. More-info actions (including the default long press on a climate-backed temperature headline) open a theme-aware extension-rendered thermostat with the original bottom-sheet container on modern themes, a split dial/status panel on wide displays, and heating/cooling/idle dial colours. For matching sheet styling and climate temperature units, use firmware a047b0a or later. Ordinary sensor.* entities retain their read-only detail cards; no thermostat is guessed. The horizontal slider is not ported yet. The built-in climate implementation must remain until parity and migration have been tested. No P4 build or device testing yet.

Mode changes atomically supersede the most recent unsent temperature adjustment for the same climate entity, matching v2. Requires host SDK operation 38 (firmware commit `7a8b4b6` or later). Already transmitted calls are not cancelled.

## Optional post-command refresh

Under Home Assistant → Climate, enable **Refresh after temperature or mode change** for integrations that report stale heating/cooling activity. The host requests `homeassistant.update_entity` once, five seconds after an acknowledged command; newer commands supersede pending refreshes. Default off. No continuous polling or retry. This can consume additional upstream API quota. Applies to inline and detail controls, and does not infer HVAC status from the target temperature.

## Widget picker and migration

On native v3 builds the built-in thermostat is compiled out. The extension registers Climate controls under the existing Home Assistant widget menu. Existing v2 thermostat placements are migrated to the native thermostat without requiring the extension to be installed at migration time. Circular layouts use the dial; horizontal layouts use buttons. Climate-backed temperature readings remain available without the extension.
