# News

Displays headlines from a Home Assistant sensor with an `entries` array (e.g. HACS Feedparser). Each entry needs a title. Other article fields are ignored; no Companion or direct RSS requests.

- In Feedparser, start with 10 entries and a five-minute refresh. Include title; other fields can be kept for Home Assistant but are not needed by Tactula.
- Set a default news feed in Home Assistant → News. Widgets inherit it automatically; choose a different feed on any individual widget if desired. Up to four selected feeds.
- Headline: rotating headline. News list: up to five visible headlines. Ticker: rotating single-line headline, optional scrolling (off by default).
- Firmware must implement the generic entity policy and attribute projection SDK (PR #273 or later). The module registers only the `entries.title` projection. This reduces the number of HA template subscriptions without changing the host's headline cache capacity.
- Missing/unavailable sensors show a status message. No article summaries, publication dates, images or article popup.

Build with `python scripts/build-news.py --firmware /path/to/firmware`. Test S3 and both P4 targets. Verify startup with News configured and autostart enabled, HA reconnect, empty entries, long titles, multiple widgets, off-screen scrolling and memory before publishing.
