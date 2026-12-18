#include "storage.h"
#include "net.h"
#include "sensors.h"
#include <LittleFS.h>
#include <math.h>
#include <time.h>

static bool     s_recording     = false;
static uint32_t s_lastLogMillis = 0;
static uint32_t s_sampleCount   = 0;
static String   s_lastSavedPath = "";
static uint32_t s_logIntervalMs = LOG_INTERVAL_MS;
constexpr const char* LOG_INTERVAL_STATE_PATH = "/recording_interval.txt";

static uint32_t intervalMinutesFor(uint32_t minutes);

static String joinDirFile(const char* dirPath, const String& entryName) {
  String clean = entryName;
  while (clean.startsWith("/")) clean.remove(0, 1);

  String base = String(dirPath);
  while (base.endsWith("/")) base.remove(base.length() - 1);
  if (!base.startsWith("/")) base = "/" + base;

  const String prefix = base.substring(1) + "/";
  if (clean.startsWith(prefix)) {
    return "/" + clean;
  }
  return base + "/" + clean;
}

static bool buildDateTimeStrings(char* dateBuf, size_t dateLen,
                                   char* timeBuf, size_t timeLen,
                                   char* stampBuf, size_t stampLen) {
  struct tm t;
  if (timeSynced() && getLocalTm(t)) {
    strftime(dateBuf,  dateLen,  "%Y-%m-%d",          &t);
    strftime(timeBuf,  timeLen,  "%H:%M:%S",          &t);
    strftime(stampBuf, stampLen, "%Y-%m-%d_%H-%M-%S", &t);
    return true;
  }

  const uint32_t upSec = millis() / 1000UL;
  snprintf(dateBuf,  dateLen,  "uptime_%lus", static_cast<unsigned long>(upSec));
  snprintf(timeBuf,  timeLen,  "%02lu:%02lu:%02lu",
           static_cast<unsigned long>((upSec / 3600UL) % 100UL),
           static_cast<unsigned long>((upSec / 60UL) % 60UL),
           static_cast<unsigned long>(upSec % 60UL));
  snprintf(stampBuf, stampLen, "uptime_%lus", static_cast<unsigned long>(upSec));
  return false;
}

static void ensureMeasurementsDir() {
  if (!LittleFS.exists(MEASUREMENTS_DIR)) {
    LittleFS.mkdir(MEASUREMENTS_DIR);
  }
}

static bool recordingShouldResume() {
  if (!LittleFS.exists(RECORDING_STATE_PATH)) return false;
  File state = LittleFS.open(RECORDING_STATE_PATH, "r");
  if (!state) return false;
  String value = state.readString();
  state.close();
  value.trim();
  return value == "1";
}

static bool writeRecordingState(bool recording) {
  File state = LittleFS.open(RECORDING_STATE_PATH, "w");
  if (!state) return false;
  state.print(recording ? "1" : "0");
  state.close();
  return true;
}

static uint32_t readLogIntervalMinutes() {
  if (!LittleFS.exists(LOG_INTERVAL_STATE_PATH)) return 5;
  File state = LittleFS.open(LOG_INTERVAL_STATE_PATH, "r");
  if (!state) return 5;
  String value = state.readString();
  state.close();
  const uint32_t minutes = value.toInt();
  return intervalMinutesFor(minutes);
}

static void appendInterruptionMarker() {
  if (!LittleFS.exists(ACTIVE_LOG_PATH)) return;

  char d[24], ti[24], st[32];
  buildDateTimeStrings(d, sizeof(d), ti, sizeof(ti), st, sizeof(st));

  File f = LittleFS.open(ACTIVE_LOG_PATH, "a");
  if (!f) return;
  f.print(String(d) + CSV_SEP + String(ti));
  for (int i = 0; i < NUM_VALUES; i++) {
    f.print(CSV_SEP);
    if (i == 0) f.print("### MESSUNTERBRECHUNG: Stromverbindung unterbrochen oder Neustart");
  }
  f.print("\r\n");
  f.close();
}

static uint32_t countActiveSamples() {
  if (!LittleFS.exists(ACTIVE_LOG_PATH)) return 0;
  File f = LittleFS.open(ACTIVE_LOG_PATH, "r");
  if (!f) return 0;

  uint32_t count = 0;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() == 0 || line.startsWith("Datum") || line.indexOf("MESSUNTERBRECHUNG") >= 0) continue;
    count++;
  }
  f.close();
  return count;
}

void setupStorage() {
  if (!LittleFS.begin()) {
    Serial.println("LittleFS nicht lesbar - formatiere...");
    LittleFS.format();
    LittleFS.begin();
  }

  ensureMeasurementsDir();

  const bool resumeRecording = recordingShouldResume();
  if (resumeRecording) {
    if (!LittleFS.exists(ACTIVE_LOG_PATH)) {
      File f = LittleFS.open(ACTIVE_LOG_PATH, "w");
      if (f) {
        f.print("Datum");
        f.print(CSV_SEP);
        f.print("Uhrzeit");
        for (int i = 0; i < NUM_VALUES; i++) {
          f.print(CSV_SEP);
          f.print(CSV_HEADER_VALUES[i]);
        }
        f.print("\r\n");
        f.close();
      }
    }

    s_recording = true;
    s_logIntervalMs = readLogIntervalMinutes() * 60UL * 1000UL;
    s_lastLogMillis = millis();
    s_sampleCount = countActiveSamples();
    appendInterruptionMarker();
    Serial.println("Laufende Messung wird nach Strom-/Geräteneustart fortgesetzt");
  } else if (LittleFS.exists(ACTIVE_LOG_PATH)) {
    char d[24], ti[24], st[32];
    buildDateTimeStrings(d, sizeof(d), ti, sizeof(ti), st, sizeof(st));
    String recovered = String(MEASUREMENTS_DIR) + "/recovered_" + String(st) + ".csv";
    if (LittleFS.rename(ACTIVE_LOG_PATH, recovered)) {
      s_lastSavedPath = recovered;
      Serial.printf("Wiederhergestellte Messung gespeichert: %s\n", recovered.c_str());
    }
  }
}

void fsUsage(size_t& used, size_t& total) {
  FSInfo info;
  LittleFS.info(info);
  used  = info.usedBytes;
  total = info.totalBytes;
}

String normPath(const String& name) {
  if (name.startsWith("/")) return name;
  return "/" + name;
}

bool isSafeLogPath(const String& p) {
  if (p.indexOf("..") >= 0) return false;
  const String dirPrefix = String(MEASUREMENTS_DIR) + "/";
  const bool inMeasurementsCsv =
    p.startsWith(dirPrefix) &&
    p.endsWith(".csv") &&
    p != ACTIVE_LOG_PATH &&
    p.substring(dirPrefix.length()).indexOf('/') < 0;
  const bool isLegacyRootLog =
    p.startsWith("/log_") &&
    p.endsWith(".csv") &&
    p.substring(1).indexOf('/') < 0;
  return inMeasurementsCsv || isLegacyRootLog;
}

String fmtFloat(float v, int decimals) {
  if (isnan(v)) return "";
  String s = String(v, decimals);
  if (DECIMAL_COMMA) s.replace('.', ',');
  return s;
}

static void deleteOldestIfFull() {
  size_t used = 0, total = 0;
  fsUsage(used, total);
  while (total > 0 && (static_cast<float>(used) / static_cast<float>(total)) > MAX_FS_USAGE) {
    String oldest = "";

    if (LittleFS.exists(MEASUREMENTS_DIR)) {
      Dir mDir = LittleFS.openDir(MEASUREMENTS_DIR);
      while (mDir.next()) {
        String p = joinDirFile(MEASUREMENTS_DIR, mDir.fileName());
        if (isSafeLogPath(p) && (oldest == "" || p < oldest)) {
          oldest = p;
        }
      }
    }

    Dir rDir = LittleFS.openDir("/");
    while (rDir.next()) {
      String p = normPath(rDir.fileName());
      if (isSafeLogPath(p) && (oldest == "" || p < oldest)) {
        oldest = p;
      }
    }

    if (oldest == "") return;
    Serial.printf("Speicher voll - loesche %s\n", oldest.c_str());
    LittleFS.remove(oldest);
    fsUsage(used, total);
  }
}

static uint32_t intervalMinutesFor(uint32_t minutes) {
  if (minutes == 2 || minutes == 10) return minutes;
  return 5;
}

static bool writeLogIntervalState(uint32_t minutes) {
  File state = LittleFS.open(LOG_INTERVAL_STATE_PATH, "w");
  if (!state) return false;
  state.print(minutes);
  state.close();
  return true;
}

bool startMeasurement(uint32_t intervalMinutes) {
  intervalMinutes = intervalMinutesFor(intervalMinutes);
  s_logIntervalMs = intervalMinutes * 60UL * 1000UL;
  ensureMeasurementsDir();
  deleteOldestIfFull();

  if (LittleFS.exists(ACTIVE_LOG_PATH)) {
    LittleFS.remove(ACTIVE_LOG_PATH);
  }

  File f = LittleFS.open(ACTIVE_LOG_PATH, "w");
  if (!f) {
    Serial.printf("Konnte %s nicht anlegen\n", ACTIVE_LOG_PATH);
    return false;
  }

  f.print("Datum");
  f.print(CSV_SEP);
  f.print("Uhrzeit");
  for (int i = 0; i < NUM_VALUES; i++) {
    f.print(CSV_SEP);
    f.print(CSV_HEADER_VALUES[i]);
  }
  f.print(CSV_SEP);
  f.print("Status");
  f.print("\r\n");
  f.close();

  if (!writeRecordingState(true) || !writeLogIntervalState(intervalMinutes)) {
    Serial.println("Konnte Messzustand nicht speichern");
    LittleFS.remove(ACTIVE_LOG_PATH);
    return false;
  }

  s_recording     = true;
  s_lastLogMillis = millis();
  s_sampleCount   = 0;

  bool ready = false;
  noInterrupts();
  ready = haveValues;
  interrupts();
  if (ready) {
    writeLogLine();
  }

  Serial.println("Messung gestartet (5-Minuten-Intervall)");
  return true;
}

bool stopMeasurement() {
  if (!s_recording) {
    return false;
  }

  s_recording = false;
  writeRecordingState(false);
  ensureMeasurementsDir();

  if (!LittleFS.exists(ACTIVE_LOG_PATH)) {
    return false;
  }

  char d[24], ti[24], st[32];
  buildDateTimeStrings(d, sizeof(d), ti, sizeof(ti), st, sizeof(st));

  String target = String(MEASUREMENTS_DIR) + "/messung_" + String(st) + ".csv";
  if (LittleFS.exists(target)) {
    target = String(MEASUREMENTS_DIR) + "/messung_" + String(st) + "_" + String(millis() % 1000UL) + ".csv";
  }

  if (LittleFS.rename(ACTIVE_LOG_PATH, target)) {
    s_lastSavedPath = target;
    Serial.printf("Messung beendet und gespeichert unter: %s\n", target.c_str());
    return true;
  }

  Serial.printf("Konnte %s nicht nach %s verschieben\n", ACTIVE_LOG_PATH, target.c_str());
  return false;
}

bool isRecording() {
  return s_recording;
}

uint32_t getRecordedSampleCount() {
  return s_sampleCount;
}

uint32_t getNextLogInSec() {
  if (!s_recording) return 0;
  const uint32_t elapsed = millis() - s_lastLogMillis;
  if (elapsed >= s_logIntervalMs) return 0;
  return (s_logIntervalMs - elapsed) / 1000UL;
}

uint32_t getLogIntervalSeconds() {
  return s_logIntervalMs / 1000UL;
}

String getLastSavedMeasurement() {
  return s_lastSavedPath;
}

String getActiveLogPath() {
  return s_recording ? String(ACTIVE_LOG_PATH) : String("");
}

void writeLogLine() {
  if (!s_recording) {
    return;
  }

  bool ready = false;
  float snap[NUM_VALUES] = {0.0f};

  noInterrupts();
  ready = haveValues;
  for (int i = 0; i < NUM_VALUES; i++) {
    snap[i] = currentValues[i];
  }
  interrupts();

  if (!ready) {
    Serial.println("Noch keine Sensorwerte vorhanden - Eintrag uebersprungen");
    return;
  }
  if (isnan(snap[1])) {
    Serial.println("Kein gueltiger A0-Rohwert vorhanden - Eintrag uebersprungen");
    return;
  }

  char dateBuf[24], timeBuf[24], stampBuf[32];
  buildDateTimeStrings(dateBuf, sizeof(dateBuf), timeBuf, sizeof(timeBuf), stampBuf, sizeof(stampBuf));

  ensureMeasurementsDir();
  deleteOldestIfFull();

  bool isNew = !LittleFS.exists(ACTIVE_LOG_PATH);
  File f = LittleFS.open(ACTIVE_LOG_PATH, "a");
  if (!f) {
    Serial.printf("Konnte %s nicht oeffnen\n", ACTIVE_LOG_PATH);
    return;
  }

  if (isNew) {
    f.print("Datum");
    f.print(CSV_SEP);
    f.print("Uhrzeit");
    for (int i = 0; i < NUM_VALUES; i++) {
      f.print(CSV_SEP);
      f.print(CSV_HEADER_VALUES[i]);
    }
    f.print(CSV_SEP);
    f.print("Status");
    f.print("\r\n");
  }

  String line = String(dateBuf) + CSV_SEP + String(timeBuf);
  for (int i = 0; i < NUM_VALUES; i++) {
    line += CSV_SEP + fmtFloat(snap[i], VALUE_DECIMALS[i]);
  }
  line += CSV_SEP;
  if (snap[1] < MOIST_RAW_MIN || snap[1] > MOIST_RAW_MAX) {
    line += "AUßERHALB_MESSBEREICH";
  }
  line += "\r\n";
  f.print(line);
  f.close();

  s_sampleCount++;
  Serial.print(ACTIVE_LOG_PATH);
  Serial.print(" <- ");
  Serial.print(line);
}

void handleLogging() {
  if (!s_recording) {
    return;
  }

  const uint32_t now = millis();
  if ((now - s_lastLogMillis) >= s_logIntervalMs) {
    s_lastLogMillis = now;
    writeLogLine();
  }
}