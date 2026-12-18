#pragma once

// Dateisystem (LittleFS) und CSV-Logging (5-Minuten-Messreihen + Ordnerablage)

#include "main.h"

void setupStorage();

// In loop() aufrufen; schreibt während aktiver Messung alle LOG_INTERVAL_MS (5 min) eine Zeile
void handleLogging();

// Schreibt sofort eine CSV-Zeile mit aktuellen Messwerten in die aktive Messdatei
void writeLogLine();

// Messung über Webinterface starten / stoppen (läuft auf dem ESP unabhängig vom Client)
bool startMeasurement(uint32_t intervalMinutes);
uint32_t getLogIntervalSeconds();
bool stopMeasurement();

// Status- und Pfadabfragen für Webinterface / main.cpp
bool     isRecording();
uint32_t getRecordedSampleCount();
uint32_t getNextLogInSec();
String   getLastSavedMeasurement();
String   getActiveLogPath();

void   fsUsage(size_t& used, size_t& total);
String normPath(const String& name);            // "datei" -> "/datei"
bool   isSafeLogPath(const String& path);       // sichere Pfade in /measurements oder /log_*.csv, kein ".."
String fmtFloat(float v, int decimals = 2);     // NaN -> "", ggf. Dezimalkomma
