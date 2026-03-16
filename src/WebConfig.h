#ifndef WEBCONFIG_H
#define WEBCONFIG_H

#include "ESPIDFBluetooth.h"
#include <Arduino.h>
#include <Preferences.h>
#include <SparkFun_u-blox_GNSS_v3.h> // Ensure you have this library installed
#include <WebServer.h>

class WebConfig {
public:
  WebConfig(uint16_t port, SFE_UBLOX_GNSS_SUPER &gnss, ESPIDFBluetooth &bt);

  // Initialize standard server mappings
  void begin();

  // Process clients, handle connections
  void handleClient();

  // Attempt connecting ZED-F9P over I2C according to user instruction
  bool initGNSS();

private:
  WebServer _server;
  SFE_UBLOX_GNSS_SUPER &_gnss;
  ESPIDFBluetooth &_bt;
  Preferences _prefs;

  // Route Handlers
  void handleRoot();
  void handleApplyConfig();
  void handleNotFound();

  // HTML Generators
  String getHtmlTemplate(const String &body);
  String getAlertMsg(const String &msg, bool isSuccess);
  String getStatusDisplay();
};

#endif // WEBCONFIG_H
