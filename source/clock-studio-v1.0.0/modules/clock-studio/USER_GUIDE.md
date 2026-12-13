# Clock Studio

Add a clock to any Tactula dashboard. No Home Assistant entity is needed.

**Works on:** Guition S3, Guition P4 and Waveshare 7B.

## Add a clock

1. Install and start Clock Studio from Extensions Manager.
2. Open the pages/tiles editor and add a Clock Studio widget.
3. Choose a face and set its appearance, then save the page. Give larger analogue or word clocks enough tile space.

## Faces and options

The six faces are classic analogue, modern analogue, flip-style digits, seven-segment LED, typography and word clock. The flip-style face uses the look of a flip clock but does not animate its panels mechanically.

Depending on the face, you can choose the time format, seconds, date, second-hand motion, theme accent and timezone offset.

By default, clocks follow Tactula's local time and daylight-saving settings. A fixed UTC offset is useful for displaying another location, but does not automatically change for that location's daylight-saving time.

## If the time is wrong

Check Tactula's time and timezone settings and its network connection. If only one clock is wrong, check whether that widget has a fixed UTC offset.
