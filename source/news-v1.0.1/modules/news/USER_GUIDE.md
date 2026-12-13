# News

Display headlines from a Home Assistant news or RSS sensor.

**Works on:** Guition S3, Guition P4 and Waveshare 7B.  
**Requires:** A Home Assistant sensor with an entries attribute containing article objects. HACS Feedparser is one option.

## Configure a feed

1. Set up the feed in Home Assistant. Check the sensor's attributes in Developer Tools: each entry needs a title. Other article fields are ignored by Tactula.
2. Start with ten entries and a five-minute feed refresh.
3. Install and start News in Extensions Manager.
4. Open Home Assistant → News in Tactula and select your default feed.
5. Add a News widget in the pages/tiles editor. It can inherit the default or use a different feed.

## Widgets

- Headline rotates through article titles.
- News list shows up to five visible headlines.
- Ticker displays a rotating single-line headline; scrolling is optional and off by default.

News supports up to four selected feeds. It reads headlines from Home Assistant, not RSS directly. Article summaries, publication dates, images and full-article popups are not displayed.

## If the feed is blank

Check that the sensor is available and that entries contains article titles. If you have an older News installation, update it to the latest version; existing feed settings and widget selections are retained by the normal extension update process.
