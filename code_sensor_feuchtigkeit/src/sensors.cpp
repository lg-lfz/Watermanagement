#include "sensors.h"
#include <math.h>

#ifndef MOIST_PIN
  #define MOIST_PIN A0
#endif

#ifndef MOIST_POWER_PIN
  #define MOIST_POWER_PIN -1
#endif

#ifndef MOIST_SETTLE_MS
  #define MOIST_SETTLE_MS 30
#endif

#ifndef ADC_SAMPLES
  #define ADC_SAMPLES 16
#endif

#ifndef SAMPLE_INTERVAL_MS
  #define SAMPLE_INTERVAL_MS 1000UL
#endif

#ifndef MOIST_RAW_DRY
  #define MOIST_RAW_DRY 880.0f
#endif

#ifndef MOIST_RAW_WET
  #define MOIST_RAW_WET 400.0f
#endif

float    currentValues[NUM_VALUES] = {0.0f, 0.0f};
uint32_t currentValuesMillis = 0;
bool     haveValues = false;

static uint32_t s_lastSample = 0;

// Rohwert linear zwischen Trocken- und Nasskalibrierung auf 0..100 % abbilden
static float rawToMoisturePercent(float raw) {
  const float dry = static_cast<float>(MOIST_RAW_DRY);
  const float wet = static_cast<float>(MOIST_RAW_WET);
  const float span = wet - dry;

  if (fabsf(span) < 1e-6f) {
    return 0.0f;
  }

  const float pct = ((raw - dry) * 100.0f) / span;
  return constrain(pct, 0.0f, 100.0f);
}

static float readMoistureRaw() {
  if (MOIST_POWER_PIN >= 0) {
    digitalWrite(MOIST_POWER_PIN, HIGH);
    if (MOIST_SETTLE_MS > 0) {
      delay(MOIST_SETTLE_MS);
    }
  }

  uint32_t sum = 0;
  const int samples = (ADC_SAMPLES > 0) ? ADC_SAMPLES : 1;

  for (int i = 0; i < samples; i++) {
    sum += static_cast<uint32_t>(analogRead(MOIST_PIN));
    delayMicroseconds(200);
    yield();
  }

  if (MOIST_POWER_PIN >= 0) {
    digitalWrite(MOIST_POWER_PIN, LOW);
  }

  return static_cast<float>(sum) / static_cast<float>(samples);
}

void setupSensors() {
  pinMode(MOIST_PIN, INPUT);

  if (MOIST_POWER_PIN >= 0) {
    pinMode(MOIST_POWER_PIN, OUTPUT);
    digitalWrite(MOIST_POWER_PIN, LOW);
  }
}

void readSensors(float* values) {
  if (values == nullptr) {
    return;
  }

  const float raw = readMoistureRaw();
  values[0] = rawToMoisturePercent(raw);
  values[1] = raw;
}

void updateCurrentValues() {
  float v[NUM_VALUES] = {0.0f, 0.0f};
  readSensors(v);

  const uint32_t nowMs = millis();

  noInterrupts();
  for (int i = 0; i < NUM_VALUES; i++) {
    currentValues[i] = v[i];
  }
  currentValuesMillis = nowMs;
  haveValues = true;
  interrupts();
}

void handleSensors() {
  const uint32_t now = millis();
  if (!haveValues || (now - s_lastSample >= SAMPLE_INTERVAL_MS)) {
    s_lastSample = now;
    updateCurrentValues();
  }
}
