# Cameras

View current snapshots from cameras already connected to Home Assistant.

1. Connect your Tactula to Home Assistant.
2. Install and start the Cameras extension.
3. In the dashboard page designer, add a Camera widget and choose a camera
   entity. Add additional Camera widgets to create your own camera dashboard.
4. Tap anywhere on a camera widget to open its expanded view.

Pictures fit the available space without stretching. Larger widgets use
higher-resolution snapshots where the shared image budget allows; non-16:9
camera images may be centre-cropped. Pictures refresh automatically while
the camera widget is visible. The module
shows snapshots, not a live video stream. A camera that cannot return a
compatible JPEG through Home Assistant will show an unavailable message and
retry. If Home Assistant reports the camera as off or unavailable, the old
picture is removed.

## Camera cycle

To show several cameras in the same space:

1. Add the **Camera cycle** widget to your dashboard in the page designer.
2. In that widget's properties, use **Add camera** to choose up to eight
   cameras. Use the up/down arrows to change their order, or remove a camera
   with the × button.
3. Set **Cycle interval (seconds)** to 5, 10, 15, 30 or 60. The default is 10.
4. Save the dashboard to the device.

Camera cycle requires firmware with the widget entity-list capability.
If upgrading from the earlier development build, choose each widget's cameras
again. Very long entity IDs may reach the existing per-widget settings size
limit before eight selections.

The widget waits for a picture before starting the dwell timer, then advances
automatically. Tap it to skip to the next camera. A failed camera is skipped
after a short delay; if a camera does not produce a picture, the cycle moves
on after a bounded wait. One second before the next slide, the widget will
try to fetch that camera's picture in advance. If the picture is ready, the
switch is immediate. If a fetch is slow, the current slide may stay on screen
for up to two extra seconds; normal loading is used if prefetch is unavailable.
Tap to skip immediately without that extra wait. The preload is best-effort
and shares a single extra image buffer across cycle widgets.
The number by the camera name shows its position in the list.

Every cycle widget has its own ordered camera list and interval and rotates
independently. For an expanded view of a
particular camera, use the ordinary Camera widget.

Frigate cameras exposed through Home Assistant can be used in the same way as
other camera entities. Detection history, object labels and Frigate controls
are outside the scope of this extension.
