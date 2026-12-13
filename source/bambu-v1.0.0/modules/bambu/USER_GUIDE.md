# Bambu Lab

Keep an eye on your printer from Tactula without opening the Bambu app.

**Works on:** Guition S3, Guition P4 and Waveshare 7B.  
**Requires:** A working Home Assistant connection and the Bambu Lab integration in Home Assistant.

## Set up your printer

1. Add your printer to Home Assistant and check that its status, temperatures and other entities update there.
2. Install and start Bambu Lab from Tactula's Extensions Manager.
3. Open the Bambu printer page in Tactula's web interface. Select the printer and choose Home Assistant Bambu integration as the connection source.
4. Optionally select a Home Assistant camera entity, set a refresh interval and give the printer a friendly display name. Save your changes.
5. Open the pages/tiles editor, choose Printers and add a Bambu widget. Select the printer for that widget.

## Widgets

Choose from the printer status and summary layouts, print progress and layer information, temperatures, AMS and spool information, chamber light, camera snapshots and printer alerts. Available information varies by printer and the entities exposed by Home Assistant. You can use different printers on different widgets. Select the AMS unit where that option is available.

The chamber-light control needs a working light entity. Camera images are snapshots, not a live video stream.

## If something is missing

Check that the printer and the relevant entities are available in Home Assistant, then check the selected printer on the widget. For missing images, check the camera entity and its refresh interval. Direct LAN mode is not available in this release; use the Home Assistant connection. Bambu Lab is now an extension rather than a separate firmware edition.
