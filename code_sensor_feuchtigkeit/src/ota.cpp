#include "ota.h"
#include <ESP8266mDNS.h>

void setupOta() {
  if (!MDNS.begin(OTA_HOSTNAME)) {
    Serial.printf("mDNS konnte nicht gestartet werden: %s.local\n", OTA_HOSTNAME);
  } else {
    Serial.printf("Webseite erreichbar ueber: http://%s.local/\n", OTA_HOSTNAME);
  }

  ArduinoOTA.setHostname(OTA_HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASSWORD);

  ArduinoOTA.onStart([]() {
    bool fw = ArduinoOTA.getCommand() == U_FLASH;
    Serial.println(fw ? "OTA: Firmware" : "OTA: Dateisystem");
    if (!fw) LittleFS.end();   // Dateisystem wird überschrieben -> vorher aushängen
  });
  ArduinoOTA.onEnd([]() { Serial.println("\nOTA fertig, Neustart"); });
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    Serial.printf("OTA: %u%%\r", done * 100 / total);
  });
  ArduinoOTA.onError([](ota_error_t e) { Serial.printf("OTA-Fehler %u\n", e); });

  ArduinoOTA.begin();
}

void handleOta() {
  ArduinoOTA.handle();
  MDNS.update();
}
