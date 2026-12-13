# Climate

Control heating and cooling from a dashboard tile or a larger thermostat popup.

**Works on:** Guition S3, Guition P4 and Waveshare 7B.  
**Requires:** A Home Assistant climate entity (for example a thermostat exposed by Tado or another integration).

## Set up a thermostat

1. Install and start Climate in Extensions Manager.
2. In the pages/tiles editor, open Home Assistant and add Climate controls.
3. Select your climate entity and choose a dial or button layout. Save your page.
4. Adjust the target temperature or select an available HVAC mode. A larger tile gives the dial more room.

The widget uses the temperature limits, units, steps and HVAC modes reported by Home Assistant. It supports single and dual temperature setpoints where the entity provides them. A dial sends the new target when you release it, not continuously while dragging.

A climate-backed temperature headline can open the thermostat through its more-info action. An ordinary temperature sensor remains read-only.

## Refresh after changes

If your thermostat integration reports stale status, open Home Assistant → Climate and enable **Refresh after temperature or mode change**. This requests one Home Assistant entity update five seconds after an acknowledged command. Leave it off unless needed; it can use extra API quota.

## If controls don't work

Check whether the climate entity is available in Home Assistant and whether it supports the command you are trying to use. Give the integration time to report the new state. Older built-in climate tiles are migrated to native climate placements in V3; install and start the extension to use those controls.
