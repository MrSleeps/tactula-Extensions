# Clock Studio

Six procedural faces: classic and modern analogue, flip-style digits, seven-segment LED, typography and word clock. Requires core local time SDK operation 27. No Home Assistant entity needed. Per-widget settings include format, seconds, date, second-hand motion, theme accent and fixed UTC offset. Local timezone follows core DST; alternative offsets do not automatically adjust for DST. Flip-style face is static, not a mechanical animation. Classic artwork is original, not copied from Keralots. Existing experimental clock remains separate.

Build using `python3 scripts/build-clock-studio.py --firmware ../ESP32-Touchscreen-bedroom` after generating the S3 compile database. Install the packaged `native-clock-studio.elf` from Firmware Builder. Hardware validation pending.

## Renderer

The analogue faces now use the host vector surface (firmware PR #237), inspired by the single-object drawing and dirty-area strategy in [TouchDeck](https://github.com/Keralots/TouchDeck), by Rafał Stolarek (MIT). Clock Studio's dial artwork is original. Flip panels retain their existing style. The current upstream TouchDeck clock source exposes Classic, Roll, Orbit, Blocks, Breakout and Rocks, not a directly reusable traditional analogue face.
