#include "sensors.h"
#include <math.h>

float    currentValues[NUM_VALUES] = {0.0f, 0.0f};
uint32_t currentValuesMillis = 0;
bool     haveValues = false;

static uint32_t s_lastSample = 0;

static float rawToMoisturePercent(float raw) {
  const float span = MOIST_RAW_WET - MOIST_RAW_DRY;
  if (fabsf(span) < 1e-6f) {
    return 0.0f;
  }

  const float pct = ((raw - MOIST_RAW_DRY) * 100.0f) / span;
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
    delayMicroseconds(250);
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

  noInterrupts();
  for (int i = 0; i < NUM_VALUES; i++) {
    currentValues[i] = v[i];
  }
  currentValuesMillis = millis();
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
