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

#ifndef MOIST_RAW_MIN
  #define MOIST_RAW_MIN 300.0f
#endif

#ifndef MOIST_RAW_MAX
  #define MOIST_RAW_MAX 700.0f
#endif

#ifndef MOIST_FEUCHTE_MIN
  #define MOIST_FEUCHTE_MIN 50.0f
#endif

#ifndef MOIST_FEUCHTE_MAX
  #define MOIST_FEUCHTE_MAX 0.0f
#endif

#ifndef MOIST_LOG_FACTOR
  #define MOIST_LOG_FACTOR -56.41f
#endif

#ifndef MOIST_LOG_OFFSET
  #define MOIST_LOG_OFFSET 371.88f
#endif

float    currentValues[NUM_VALUES] = {0.0f, 0.0f};
uint32_t currentValuesMillis = 0;
bool     haveValues = false;

static uint32_t s_lastSample = 0;

// Nur Rohwerte 300..700 auswerten. Die Endpunkte werden gemaess Vorgabe
// exakt gesetzt; dazwischen gilt die logarithmische Formel.
static float rawToMoisturePercent(float raw) {
  if (!isfinite(raw) || raw < MOIST_RAW_MIN || raw > MOIST_RAW_MAX) {
    return NAN;
  }
  if (raw <= MOIST_RAW_MIN) {
    return MOIST_FEUCHTE_MIN;
  }
  if (raw >= MOIST_RAW_MAX) {
    return MOIST_FEUCHTE_MAX;
  }

  const float pct = MOIST_LOG_FACTOR * logf(raw) + MOIST_LOG_OFFSET;
  return constrain(pct, MOIST_FEUCHTE_MAX, MOIST_FEUCHTE_MIN);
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
  const float moisture = rawToMoisturePercent(raw);
  if (isnan(moisture)) {
    values[0] = NAN;
  } else {
    values[0] = moisture;
  }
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
