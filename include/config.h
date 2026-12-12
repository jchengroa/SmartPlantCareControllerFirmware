#pragma once
#include <stdint.h>
constexpr char MQTT_HOST[] = "t6caa631.ala.asia-southeast1.emqxsl.com";
constexpr int MQTT_PORT = 8883;
constexpr char TOPIC[] = "hydroponics/esp32-01";
constexpr bool ENABLE_RELAYS = true; // enabled for supervised relay testing
constexpr bool RELAY_ACTIVE_LOW = true; // verify module first
constexpr int SOIL_DRY = 3000, SOIL_WET = 1300; // calibrate
constexpr bool WATER_ACTIVE_HIGH = false; // MOSFET inverter: wet=LOW, dry=HIGH
constexpr uint32_t WATER_WET_CONFIRM_MS = 1500;

constexpr int SOIL_PIN=34, WATER_PIN=26, PUMP_PIN=16, LIGHT_PIN=17;
constexpr int SYSTEM_LED=18, PUMP_LED=19, LIGHT_LED=23, WARNING_LED=27;
constexpr int BUZZER_PIN=-1; // optional active buzzer; configure a free pin
constexpr int LCD_ADDRESS=0x27;
constexpr float TARGET_LUX=100;
constexpr int LIGHT_START_HOUR=0, LIGHT_END_HOUR=24;
constexpr uint32_t SAMPLE_MS=1000, TELEMETRY_MS=10000, PAGE_MS=3000;
constexpr uint32_t PUMP_MAX_MS=15000, PUMP_REST_MS=10000, MANUAL_MS=60000;
constexpr int SOIL_OUTLIER_ADC=150;
