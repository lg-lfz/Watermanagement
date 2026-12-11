#pragma once

// Messwerte erfassen (1-Sekunden-Live-Werte für NodeMCU ESP8266 + BerryBase CAP-SHYG)

#include "main.h"

// Zuletzt gemessene Werte. Nur aus loop() heraus aktualisieren
// (updateCurrentValues / handleSensors); Webserver-Handler lesen nur.
extern float    currentValues[NUM_VALUES];
extern uint32_t currentValuesMillis;
extern bool     haveValues;

void setupSensors();

// Liest alle Sensoren in values[0..NUM_VALUES-1]. Blockiert kurz (delay/yield) ->
// nicht aus Webserver-Handlern aufrufen!
void readSensors(float* values);

// Misst neu und übernimmt die Werte in currentValues
void updateCurrentValues();

// In loop() aufrufen; aktualisiert alle SAMPLE_INTERVAL_MS (1 s) die Live-Werte
void handleSensors();
