# News

Display headlines from a Home Assistant news or RSS sensor.

**Works on:** Guition S3, Guition P4 and Waveshare 7B.  
**Requires:** A Home Assistant sensor with an entries attribute containing article objects. HACS Feedparser is one option.

## Configure a feed

1. Set up the feed in Home Assistant. Check the sensor's attributes in Developer Tools: each entry needs a title; summary and published are optional.
2. Start with ten entries or fewer and a five-minute feed refresh. Keep the attributes small; very large feeds can exceed the device's Home Assistant WebSocket limits.
3. Install and start News in Extensions Manager.
4. Open Home Assistant → News in Tactula and select your default feed.
5. Add a News widget in the pages/tiles editor. It can inherit the default or use a different feed.

## Widgets

- Headline rotates through articles, with an optional summary.
- News list shows up to five visible headlines.
- Ticker displays a rotating single-line headline; scrolling is optional and off by default.

News supports up to four selected feeds. It reads data from Home Assistant, not RSS directly. Images and full-article popups are not available in this release.

## If the feed is blank

Check that the sensor is available and that entries contains article titles. Reduce the number of entries or the size of summaries if the device struggles to receive the feed. Long summaries may be truncated to fit.
