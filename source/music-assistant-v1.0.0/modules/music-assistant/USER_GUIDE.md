# Music Assistant

Turn Tactula into a dedicated music controller. Browse your collection, control playback and choose what plays next. Audio is played by Music Assistant through your selected player, not by Tactula itself.

## Requirements

- Tactula v3 firmware containing the Music Assistant library and popup SDK and required LVGL exports.
- A configured Home Assistant connection with Music Assistant installed and at least one Music Assistant media player.

No separate Music Assistant token or server URL is required.

## Getting started

1. Install and start Music Assistant under **Extensions**. Enable automatic startup if desired.
2. Open **Media > Music Assistant** and configure your players and default player.
3. Choose the Music Assistant entity rather than the speaker's separate native integration entity.
4. Open **Pages & tiles** and add your preferred widgets.

## Widgets

### Music player

Now playing information, artwork, play/pause, previous/next, volume, shuffle and repeat, subject to player capabilities. Works alongside the standard Media Player extension.

Select **Browse music** on a sufficiently large player widget to open the library in a themed popup without leaving the current page. The popup uses the source widget's player.

### Music library

Browse playlists, albums, artists, tracks, radio and the current queue. Search with the on-screen keyboard, filter favourites or sort by recently played music. Search results can be filtered by media type.

Tap a track, playlist or radio item to play it. Library albums open their tracks and artists open their albums. Use Back to return or the collection action to play, add or queue the entire collection.

The standalone library lets you temporarily select a different configured player without changing the saved default or other widgets. Larger layouts use a sidebar; smaller layouts use a category menu. A full page is recommended.

Results are loaded in bounded pages. Artwork is fetched when available; missing artwork displays a music icon.

### Music presets

Configure up to four shortcuts using a display name and exact media URI, for example `library://playlist/123`. Blank or invalid presets are disabled.

## Playback and queue

- **Play:** Play selected music immediately.
- **Add:** Add selected music to the queue.
- **Next:** Play selected music next.

The Queue category is a read-only view. Select Refresh to update it. An accepted playback request does not guarantee that playback started.

## Limitations

Full queue editing, speaker grouping and playback transfer are not supported. Media availability depends on your providers and library. Large responses may be rejected to protect device stability. Player selection is limited to configured entities.

## Troubleshooting

- **No players:** Check Music Assistant and configure its entities in Tactula.
- **Music does not play:** Try the same item directly in Music Assistant; check provider availability.
- **Browse music missing:** Enlarge the widget and verify firmware popup SDK support.
- **Missing artwork:** Some items do not provide images.
- **ELF relocation failed:** Install matching firmware containing the required SDK and LVGL exports. A firmware version label alone does not guarantee compatibility with isolated development builds.

## Supported build targets

Guition ESP32-S3 3.5-inch, Guition ESP32-P4 10.1-inch and Waveshare ESP32-P4 7-inch.

## Changelog

### v1.0.0

- Initial public release.
- Music player, Music library and Music presets widgets.
- Library search, favourites, recent ordering and collection navigation.
- Queue viewing and play/add/next actions.
- Configurable players, integrated library popup and artwork.
- Responsive native layouts and bounded asynchronous library requests.
