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

void setupStorage() {
  if (!LittleFS.begin()) {
    Serial.println("LittleFS nicht lesbar - formatiere...");
    LittleFS.format();
    LittleFS.begin();
  }

  ensureMeasurementsDir();

  if (LittleFS.exists(ACTIVE_LOG_PATH)) {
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
  const bool inMeasurementsCsv = p.startsWith(dirPrefix) && p.endsWith(".csv") && (p != ACTIVE_LOG_PATH);
  const bool isLegacyRootLog   = p.startsWith("/log_") && p.endsWith(".csv");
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

bool startMeasurement() {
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
  f.print("\r\n");
  f.close();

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
  if (elapsed >= LOG_INTERVAL_MS) return 0;
  return (LOG_INTERVAL_MS - elapsed) / 1000UL;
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
    f.print("\r\n");
  }

  String line = String(dateBuf) + CSV_SEP + String(timeBuf);
  for (int i = 0; i < NUM_VALUES; i++) {
    line += CSV_SEP + fmtFloat(snap[i], VALUE_DECIMALS[i]);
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
  if ((now - s_lastLogMillis) >= LOG_INTERVAL_MS) {
    s_lastLogMillis = now;
    writeLogLine();
  }
}