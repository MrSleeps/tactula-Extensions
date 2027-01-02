# Weather Plus

Add current conditions, forecasts and wind information to your Tactula dashboard.

**Works on:** Guition S3, Guition P4 and Waveshare 7B.  
**Requires:** A Home Assistant weather entity with the forecast types you want to display.

## Set up your weather

1. Add or check a weather integration in Home Assistant.
2. Install and start Weather Plus in Extensions Manager.
3. Open the pages/tiles editor and add a Weather Plus widget. Select a weather entity and save.
4. Open Home Assistant → Weather Plus to configure the weather popup, including its forecast entity and hourly/daily sections.

## Widgets and appearance

- Weather Plus dashboard shows current conditions and opens the weather popup.
- Hourly forecast shows the coming hours.
- Daily forecast shows the coming days.
- Wind & conditions shows wind and other available conditions.

Forecast widgets can display three to six entries. Icons, temperatures, time/day labels and rain chance (or daily low temperatures) scale to the available tile space. Shallow tiles use a compact layout; enlarge the tile to see all forecast details. You can customise the weather icon colour and enable or disable animations where supported. If animations are slow on the S3, turn them off.

## If forecasts are missing

Check that your Home Assistant integration supports the requested hourly or daily forecast. A weather entity can report current conditions without providing both forecast types. Check that the selected forecast entity is available and allow a little time for it to load.
