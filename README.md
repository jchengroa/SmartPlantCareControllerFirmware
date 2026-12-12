# ESP32 smart hydroponics
Open this folder (not src) in VS Code PlatformIO. Build, upload, monitor at 115200.
Includes your supplied CA and private secrets.h; do not share this archive or commit secrets.
LCD rotates every 3 seconds: temperature/humidity, lux/soil, water/pump/light.
GPIO26: dry HIGH, wet LOW. Wet confirmation 1.5 s; dry immediate on next local loop.
GPIO34 soil; GPIO21/22 I2C; GPIO16/17 relay; GPIO18/19/23/27 LEDs.
Relay outputs are ENABLED in config.h for supervised testing. Automatic control can energize them after startup. Verify 3.3 V input compatibility, polarity and wiring with loads disconnected before connecting loads. The PlatformIO configuration includes the Network include-path workaround. LEDs/LCD report commanded relay output, not physical feedback.
Soil calibration 3000 dry/1300 wet is provisional. Nine samples, median, reject samples >150 ADC counts from median, median of retained samples; cumulative rejection counter.
Light default 100 lux, 00:00–24:00 Philippine time (NTP) for supervised testing; restore LIGHT_START_HOUR=6 and LIGHT_END_HOUR=18 for normal operation; no valid clock means light off. After initial sync, local clock continues offline until reset. Manual commands expire after 60 s or network disconnect and cannot bypass water/soil pump protection or light schedule.
Pump max 15 s, rest 10 s. Water sensor is a point detector, not percentage. A disconnected signal is safe only with a working gate pulldown and drain pullup. A stuck sensor cannot be diagnosed from one digital input.
Optional active buzzer disabled (BUZZER_PIN=-1); configure only after verifying wiring and driver.
MQTT topics: hydroponics/esp32-01/telemetry, /status (online/offline), /command.
Commands non-retained: {"mode":"manual","pump":true,"light":false} or {"mode":"auto"}.
Do not publish retained commands. Clear any existing retained command before operating.
Telemetry every 10 s; local sensing every 1 s; water polling and control each loop.
No actual compilation or hardware testing performed here. LCD address 0x27, SHT31 0x44 assumed; adjust if needed.
