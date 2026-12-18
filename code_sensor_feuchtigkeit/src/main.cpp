/*
 * ESP8266 (NodeMCU v2) Bodenfeuchte-Logger (BerryBase CAP-SHYG an A0)
 * --------------------------------------------------------------------------
 * - WLAN + NTP (MEZ/MESZ), Fallback-AP, Browser-Zeit       -> net.cpp
 * - Kapazitiver Feuchtesensor an A0, Live-Werte alle 1 s    -> sensors.h / sensors.cpp
 * - 5-Minuten-Messreihen (Start/Stop), Ablage im Ordner
 *   mit Datum/Uhrzeit & ~90 % Speicherbereinigung         -> storage.h / storage.cpp
 * - Webseite mit 1s-Live-Werten, Start/Stop, Plot & CSV     -> web.h / web.cpp
 * - OTA-Update über WLAN                                    -> ota.cpp
 *
 * Einstellungen: config.h, Zugangsdaten: secrets.ini
 */

#include "main.h"
#include "net.h"
#include "sensors.h"
#include "storage.h"
#include "web.h"
#include "ota.h"

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();

  setupStorage();
  setupSensors();
  updateCurrentValues();
  if (isRecording()) {
    writeLogLine();
  }

  connectWifi();
  setupTime();
  setupWebServer();
  setupOta();
}

void loop() {
  handleOta();
  handleWifi();
  handleTime();
  handleSensors();
  handleLogging();
}
