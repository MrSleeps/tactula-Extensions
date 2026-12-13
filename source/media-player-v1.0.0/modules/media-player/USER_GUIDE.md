# Media Player

Control Home Assistant media players from a Tactula dashboard, including music players, speakers and TVs.

**Works on:** Guition S3, Guition P4 and Waveshare 7B.  
**Requires:** A working Home Assistant connection and a media_player entity.

## Set up a player

1. Install and start Media Player in Extensions Manager.
2. Open the pages/tiles editor, choose Media and add Player.
3. Select a Home Assistant media player. Use the default player setting where available if several widgets should use the same device.
4. Save the page and try playback and volume controls.

The widget can show media titles, artists, source or app information, artwork and playback progress when Home Assistant provides them. Available controls depend on the player's supported features, including play/pause, previous/next, volume, mute, stop, source selection, seek, shuffle, repeat and power.

## TV and speaker differences

Some TVs report their current app but not whether a programme is playing. In that case a combined play/pause control is used where appropriate. Album artwork, progress and source lists are not guaranteed for every integration.

## Troubleshooting

If a player is unavailable, check it in Home Assistant first. If a button or artwork is missing, check what the media player entity exposes. Tactula cannot obtain playback information that the integration does not provide.
