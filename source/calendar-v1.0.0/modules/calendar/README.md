# Calendar development

Native read-only calendar module for S3 and P4. It uses ABI 1's append-only calendar operation (64) and capability bit (20). The matching firmware SDK must implement that operation. The native module never receives HA credentials or raw calendar responses.

`scripts/build-calendar.py --firmware /path/to/tactula` uses the target firmware compilation database and audits the ELF imports against the target runtime exports. For initial development builds select Calendar (custom module ID `calendar`) and the matching module and firmware SDK PRs in Firmware Builder.

Test the full-width month widget and compact agenda, date taps and month/page navigation, all-day and overnight events, empty and unavailable calendars, reconnects, timezone/DST boundaries, and repeated module unload/reload across each board before publishing.

Native host-test: `g++ -std=c++17 -I sdk/include -I tests/calendar_mock tests/calendar_test.cpp -o /tmp/calendar-test && /tmp/calendar-test`. This exercises the C++ module with a simulated host; it is not a hardware or cross-compiler test.
