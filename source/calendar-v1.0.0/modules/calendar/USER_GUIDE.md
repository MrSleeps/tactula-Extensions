# Calendar

Keep track of appointments, birthdays and upcoming events directly on Tactula using your existing Home Assistant calendars. No additional login or token is required.

## Requirements

- Tactula v3 firmware containing Calendar SDK support.
- A configured Home Assistant connection and at least one `calendar.*` entity (for example Local Calendar, Google Calendar or CalDAV).

## Getting started

1. Install and start Calendar under **Extensions**. Enable automatic startup if desired.
2. Open **Home Assistant > Calendar** and select a default calendar.
3. Open **Pages & tiles** and add Calendar agenda or Calendar month.
4. Leave the tile entity blank to inherit the default, or select a different calendar.

## Widgets

### Calendar agenda

Displays ongoing and upcoming events over the next 14 days, including timed, all-day and multi-day events and locations when available. Use the arrows to browse additional events.

### Calendar month

A Monday-first monthly calendar with event counts (or an asterisk on smaller displays). Tap a date to view its events, use the arrows to change months, or select Today to return to the current month. Wide P4 tiles display the agenda alongside the grid; narrower tiles use a separate day view with a Month button. A full page is recommended.

Times follow the device timezone and 12/24-hour preference. All-day events retain their calendar dates.

## Refresh and limits

Events are fetched when needed by visible widgets and cached in RAM for five minutes. Background refreshes preserve the last successful results when possible. Calendar events are not written to flash.

Up to four distinct calendar entities can be used across widgets. Each widget displays one calendar. Calendar is read-only; edit events in Home Assistant or your calendar app.

Each requested range retains up to 48 events. Responses larger than 64 KiB are rejected to protect device stability.

## Troubleshooting

- **Choose a calendar:** Configure the default or tile entity.
- **Waiting for clock:** Check device time synchronisation.
- **Unavailable:** Check Home Assistant connectivity and the calendar entity.
- **Cached:** Previously retrieved events are displayed.
- **Limited:** The response exceeded the event limit or contained an unreadable row.

## Supported build targets

Guition ESP32-S3 3.5-inch, Guition ESP32-P4 10.1-inch and Waveshare ESP32-P4 7-inch.

## Changelog

### v1.0.0

- Initial public release.
- Agenda and interactive month widgets.
- Home Assistant calendar integration, multiple calendar entities, background refresh and responsive layouts.
