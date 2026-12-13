# News

Displays articles from a Home Assistant sensor with an `entries` array (e.g. HACS Feedparser). Each entry must have a title; summary and published are optional. No Companion or direct RSS requests.

- In Feedparser, use 10 entries or fewer, a 5 minute refresh, and include title, summary, link, published and id only. Avoid oversized HA WebSocket frames; large feeds may not arrive at the device.
- Set a default news feed in Home Assistant → News. Widgets inherit it automatically; choose a different feed on any individual widget if desired. Up to four selected feeds.
- Headline: rotating headline with optional summary. News list: up to five visible headlines. Ticker: rotating single-line headline, optional scrolling (off by default).
- Firmware must implement the generic entity policy and attribute projection SDK (PR #273 or later). The module declares its default field, discovery array and attribute projections; no News-specific host accessor is used.
- Missing/unavailable sensors show a status message. No image or article popup in the first version; summaries are bounded to 128 bytes.

Build with `python scripts/build-news.py --firmware /path/to/firmware`. Test S3 first, then both P4 targets. Verify feed reconnect, empty entries, long titles, multiple widgets, off-screen scrolling and memory before publishing.
