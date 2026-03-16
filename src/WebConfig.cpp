#include "WebConfig.h"
#include <Arduino.h>
#include <Wire.h>

// Define default port
WebConfig::WebConfig(uint16_t port, SFE_UBLOX_GNSS_SUPER &gnss,
                     ESPIDFBluetooth &bt)
    : _server(port), _gnss(gnss), _bt(bt) {}

void WebConfig::begin() {
  // Setup NVS keys via Preferences
  _prefs.begin("gnss_cfg", false);

  // Attempt connecting ZED-F9P if it's connected via standard I2C (Wire) or
  // similar. The main routine might be doing it, so we'll provide the handler
  // routes.

  _server.on("/", HTTP_GET, [this]() { handleRoot(); });

  _server.on("/apply", HTTP_POST, [this]() { handleApplyConfig(); });

  _server.onNotFound([this]() { handleNotFound(); });

  _server.begin();
  Serial.println("[WebConfig] HTTP server started.");

  // Attempt to initialize GNSS on boot with saved settings
  initGNSS();
}

bool WebConfig::initGNSS() {
  String portChoice = _prefs.getString("port", "I2C");
  uint32_t baud = _prefs.getString("baudRate", "38400").toInt();
  bool success = false;

  Serial.printf("[WebConfig] Initializing GNSS on port: %s\n",
                portChoice.c_str());

  if (portChoice == "I2C") {
    Wire.begin();
    success = _gnss.begin(Wire);
  } else if (portChoice == "Serial1") {
    Serial1.begin(baud, SERIAL_8N1, 32, 33);
    success = _gnss.begin(Serial1);
  } else if (portChoice == "Bluetooth") {
    success = _gnss.begin(_bt);
  }

  if (success) {
    Serial.println("[WebConfig] GNSS connected successfully.");

    // Apply saved protocol settings to ALL ports (covers Bluetooth on UART1/USB
    // etc)
    _gnss.setI2COutput(COM_TYPE_UBX | COM_TYPE_NMEA | COM_TYPE_RTCM3);
    _gnss.setUART1Output(COM_TYPE_UBX | COM_TYPE_NMEA | COM_TYPE_RTCM3);
    _gnss.setUART2Output(COM_TYPE_UBX | COM_TYPE_NMEA | COM_TYPE_RTCM3);
    _gnss.setUSBOutput(COM_TYPE_UBX | COM_TYPE_NMEA | COM_TYPE_RTCM3);
    _gnss.setSPIOutput(COM_TYPE_UBX | COM_TYPE_NMEA | COM_TYPE_RTCM3);

    // Apply saved advanced settings
    String measRate = _prefs.getString("measRate", "1");
    String dynModelStr = _prefs.getString("dynModel", "0");
    String rtkMode = _prefs.getString("rtkMode", "Disabled");

    _gnss.setNavigationFrequency(measRate.toInt());
    _gnss.setDynamicModel((dynModel)dynModelStr.toInt());

    if (rtkMode == "SurveyIn" || rtkMode == "Fixed") {
      Serial.println(
          "[WebConfig] Base mode detected. Enabling RTCM on I2C/UART1/USB...");

      uint32_t rtcmTypes[] = {UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1005_I2C,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1074_I2C,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1084_I2C,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1094_I2C,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1124_I2C,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1230_I2C,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE4072_0_I2C};

      for (int i = 0; i < 7; i++) {
        uint8_t rate =
            (i >= 5 ? 10 : 1); // 1230 and 4072.0 at 10s, others at 1s

        // Port-agnostic activation: set on I2C, UART1, and USB
        uint32_t i2cKey = rtcmTypes[i];
        uint32_t uart1Key = i2cKey + (UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1005_UART1 -
                                      UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1005_I2C);
        uint32_t usbKey = i2cKey + (UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1005_USB -
                                    UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1005_I2C);

        _gnss.setVal8(i2cKey, rate);
        _gnss.setVal8(uart1Key, rate);
        _gnss.setVal8(usbKey, rate);
      }

      if (rtkMode == "SurveyIn") {
        float svAcc = _prefs.getString("svAcc", "1.0").toFloat();
        uint32_t svDur = _prefs.getString("svDur", "60").toInt();
        _gnss.enableSurveyModeFull(svDur, svAcc);
      } else {
        double lat = _prefs.getString("fixedLat", "0.0").toDouble();
        double lon = _prefs.getString("fixedLon", "0.0").toDouble();
        float alt = _prefs.getString("fixedAlt", "0.0").toFloat();
        _gnss.setStaticPosition((int32_t)(lat * 10000000.0),
                                (int32_t)(lon * 10000000.0),
                                (int32_t)(alt * 100.0), true);
      }
    } else {
      _gnss.disableSurveyMode();
    }

    Serial.printf(
        "[WebConfig] Applied MeasRate: %s Hz, DynModel: %s, RTK: %s on %s\n",
        measRate.c_str(), dynModelStr.c_str(), rtkMode.c_str(),
        portChoice.c_str());
  } else {
    Serial.println("[WebConfig] GNSS connection failed.");
  }
  return success;
}

void WebConfig::handleClient() { _server.handleClient(); }

void WebConfig::handleRoot() {
  Serial.println("[WebConfig] Handing / request...");

  String portChoice = _prefs.getString("port", "I2C");
  String baudRate = _prefs.getString("baudRate", "38400");
  String measRate = _prefs.getString("measRate", "1");
  String dynModel = _prefs.getString("dynModel", "0");
  String rtkMode = _prefs.getString("rtkMode", "Disabled");

  bool gnssStatus = _gnss.isConnected();

  if (!gnssStatus && portChoice == "Bluetooth" && _bt.isConnected()) {
    Serial.println("[WebConfig] GNSS not connected but BT is ready. Retrying "
                   "initGNSS...");
    gnssStatus = initGNSS();
  }

  String formHtml = getStatusDisplay();
  formHtml +=
      R"RAW(
    <form action="/apply" method="POST">
        <h3>Communication Settings</h3>
        <label>Hardware Port:</label>
        <select name="port">
            <option value="I2C" )RAW" +
      String(portChoice == "I2C" ? "selected" : "") + R"RAW(>I2C</option>
            <option value="Serial1" )RAW" +
      String(portChoice == "Serial1" ? "selected" : "") +
      R"RAW(>Serial1 (RX:32, TX:33)</option>
            <option value="Bluetooth" )RAW" +
      String(portChoice == "Bluetooth" ? "selected" : "") +
      R"RAW(>Bluetooth</option>
        </select><br>
        <label>Baud Rate:</label>
        <select name="baud">
            <option value="9600" )RAW" +
      String(baudRate == "9600" ? "selected" : "") + R"RAW(>9600</option>
            <option value="38400" )RAW" +
      String(baudRate == "38400" ? "selected" : "") + R"RAW(>38400</option>
            <option value="115200" )RAW" +
      String(baudRate == "115200" ? "selected" : "") + R"RAW(>115200</option>
        </select>

        <h3>GNSS Settings</h3>
        <label>Measurement Rate (Hz):</label>
        <select name="measRate">
            <option value="1" )RAW" +
      String(measRate == "1" ? "selected" : "") + R"RAW(>1 Hz</option>
            <option value="4" )RAW" +
      String(measRate == "4" ? "selected" : "") + R"RAW(>4 Hz</option>
            <option value="5" )RAW" +
      String(measRate == "5" ? "selected" : "") + R"RAW(>5 Hz</option>
            <option value="10" )RAW" +
      String(measRate == "10" ? "selected" : "") + R"RAW(>10 Hz</option>
        </select><br>
        <label>Dynamic Model:</label>
        <select name="dynModel">
            <option value="0" )RAW" +
      String(dynModel == "0" ? "selected" : "") + R"RAW(>Portable</option>
            <option value="2" )RAW" +
      String(dynModel == "2" ? "selected" : "") + R"RAW(>Stationary</option>
            <option value="3" )RAW" +
      String(dynModel == "3" ? "selected" : "") + R"RAW(>Pedestrian</option>
            <option value="4" )RAW" +
      String(dynModel == "4" ? "selected" : "") + R"RAW(>Automotive</option>
        </select>

        <h3>RTK Settings</h3>
        <label>RTK Mode:</label>
        <select name="rtkMode">
            <option value="Disabled" )RAW" +
      String(rtkMode == "Disabled" ? "selected" : "") +
      R"RAW(>Disabled</option>
            <option value="SurveyIn" )RAW" +
      String(rtkMode == "SurveyIn" ? "selected" : "") +
      R"RAW(>Base: Survey-In</option>
            <option value="Fixed" )RAW" +
      String(rtkMode == "Fixed" ? "selected" : "") +
      R"RAW(>Base: Fixed Coordinates</option>
            <option value="Rover" )RAW" +
      String(rtkMode == "Rover" ? "selected" : "") +
      R"RAW(>Rover (NTRIP Client)</option>
        </select><br>
        
        <div id="surveyInParams" style="margin-top:10px; border:1px solid #ccc; padding:10px; )RAW" +
      String(rtkMode == "SurveyIn" ? "" : "display:none;") + R"RAW(">
            <label>Survey-In Target Accuracy (m):</label>
            <input type="text" name="svAcc" value=")RAW" +
      _prefs.getString("svAcc", "1.0") + R"RAW("><br>
            <label>Survey-In Min Duration (s):</label>
            <input type="text" name="svDur" value=")RAW" +
      _prefs.getString("svDur", "60") + R"RAW("><br>
        </div>

        <div id="fixedParams" style="margin-top:10px; border:1px solid #ccc; padding:10px; )RAW" +
      String(rtkMode == "Fixed" ? "" : "display:none;") + R"RAW(">
            <label>Fixed Latitude (deg):</label>
            <input type="text" name="fixedLat" value=")RAW" +
      _prefs.getString("fixedLat", "0.0") + R"RAW("><br>
            <label>Fixed Longitude (deg):</label>
            <input type="text" name="fixedLon" value=")RAW" +
      _prefs.getString("fixedLon", "0.0") + R"RAW("><br>
            <label>Fixed Altitude (m):</label>
            <input type="text" name="fixedAlt" value=")RAW" +
      _prefs.getString("fixedAlt", "0.0") + R"RAW("><br>
        </div>

        <div id="roverParams" style="margin-top:10px; border:1px solid #ccc; padding:10px; )RAW" +
      String(rtkMode == "Rover" ? "" : "display:none;") + R"RAW(">
            <label>NTRIP Host:</label>
            <input type="text" name="ntHost" value=")RAW" +
      _prefs.getString("ntHost", "") + R"RAW("><br>
            <label>NTRIP Port:</label>
            <input type="text" name="ntPort" value=")RAW" +
      _prefs.getString("ntPort", "2101") + R"RAW("><br>
            <label>Mountpoint:</label>
            <input type="text" name="ntMount" value=")RAW" +
      _prefs.getString("ntMount", "") + R"RAW("><br>
            <label>User:</label>
            <input type="text" name="ntUser" value=")RAW" +
      _prefs.getString("ntUser", "") + R"RAW("><br>
            <label>Password:</label>
            <input type="password" name="ntPass" value=")RAW" +
      _prefs.getString("ntPass", "") + R"RAW("><br>
        </div>

        <script>
            document.querySelector('[name=rtkMode]').addEventListener('change', function() {
                document.getElementById('surveyInParams').style.display = (this.value === 'SurveyIn') ? 'block' : 'none';
                document.getElementById('fixedParams').style.display = (this.value === 'Fixed') ? 'block' : 'none';
                document.getElementById('roverParams').style.display = (this.value === 'Rover') ? 'block' : 'none';
            });
        </script>
        
        <button type="submit" name="action" value="apply" style="margin-top:20px; padding:10px; background:#28a745; color:white; border:none;">Apply & Save RAM</button>
        <button type="submit" name="action" value="save" style="margin-top:20px; padding:10px; background:#007bff; color:white; border:none;">Permanently Save (Flash)</button>
    </form>
  )RAW";

  _server.send(200, "text/html", getHtmlTemplate(formHtml));
}

void WebConfig::handleApplyConfig() {
  String message = "";
  bool success = true;

  if (_server.hasArg("port")) {
    String portChoice = _server.arg("port");
    String baudRateChoice = _server.arg("baud");
    String measRate = _server.arg("measRate");
    String dynModelStr = _server.arg("dynModel");
    String rtkMode = _server.arg("rtkMode");
    String action = _server.arg("action");

    _prefs.putString("port", portChoice);
    _prefs.putString("baudRate", baudRateChoice);
    _prefs.putString("measRate", measRate);
    _prefs.putString("dynModel", dynModelStr);
    _prefs.putString("rtkMode", rtkMode);

    // Save extra RTK params
    if (_server.hasArg("svAcc"))
      _prefs.putString("svAcc", _server.arg("svAcc"));
    if (_server.hasArg("svDur"))
      _prefs.putString("svDur", _server.arg("svDur"));
    if (_server.hasArg("ntHost"))
      _prefs.putString("ntHost", _server.arg("ntHost"));
    if (_server.hasArg("ntPort"))
      _prefs.putString("ntPort", _server.arg("ntPort"));
    if (_server.hasArg("ntMount"))
      _prefs.putString("ntMount", _server.arg("ntMount"));
    if (_server.hasArg("ntUser"))
      _prefs.putString("ntUser", _server.arg("ntUser"));
    if (_server.hasArg("ntPass"))
      _prefs.putString("ntPass", _server.arg("ntPass"));

    // Save Fixed Coordinates
    if (_server.hasArg("fixedLat"))
      _prefs.putString("fixedLat", _server.arg("fixedLat"));
    if (_server.hasArg("fixedLon"))
      _prefs.putString("fixedLon", _server.arg("fixedLon"));
    if (_server.hasArg("fixedAlt"))
      _prefs.putString("fixedAlt", _server.arg("fixedAlt"));

    if (initGNSS()) {
      _gnss.setNavigationFrequency(measRate.toInt());
      _gnss.setDynamicModel((dynModel)dynModelStr.toInt());

      // Define message keys for RTCM output (Base modes)
      uint32_t keys[] = {UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1005_I2C,
                         UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1074_I2C,
                         UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1084_I2C,
                         UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1094_I2C,
                         UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1124_I2C,
                         UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1230_I2C,
                         UBLOX_CFG_MSGOUT_RTCM_3X_TYPE4072_0_I2C};
      if (portChoice == "Serial1" || portChoice == "Bluetooth") {
        keys[0] = UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1005_UART1;
        keys[1] = UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1074_UART1;
        keys[2] = UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1084_UART1;
        keys[3] = UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1094_UART1;
        keys[4] = UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1124_UART1;
        keys[5] = UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1230_UART1;
        keys[6] = UBLOX_CFG_MSGOUT_RTCM_3X_TYPE4072_0_UART1;
      }

      if (rtkMode == "SurveyIn") {
        float svAccMeters = _server.arg("svAcc").toFloat();
        uint32_t svDurSeconds = _server.arg("svDur").toInt();
        _gnss.enableSurveyModeFull(svDurSeconds, svAccMeters);
        for (int i = 0; i < 7; i++)
          _gnss.setVal8(keys[i], (i >= 5 ? 10 : 1));
        message = "RTK Survey-In Started. ";
      } else if (rtkMode == "Fixed") {
        double lat = _server.arg("fixedLat").toDouble();
        double lon = _server.arg("fixedLon").toDouble();
        float alt = _server.arg("fixedAlt").toFloat();
        _gnss.setStaticPosition((int32_t)(lat * 10000000.0),
                                (int32_t)(lon * 10000000.0),
                                (int32_t)(alt * 100.0), true);
        for (int i = 0; i < 7; i++)
          _gnss.setVal8(keys[i], (i >= 5 ? 10 : 1));
        message = "RTK Fixed Coordinates Applied. ";
      } else {
        _gnss.disableSurveyMode();
        // Disable all RTCM messages on both ports just to be safe
        uint32_t allKeys[] = {UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1005_I2C,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1074_I2C,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1084_I2C,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1094_I2C,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1124_I2C,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1230_I2C,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1005_UART1,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1074_UART1,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1084_UART1,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1094_UART1,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1124_UART1,
                              UBLOX_CFG_MSGOUT_RTCM_3X_TYPE1230_UART1};
        for (int i = 0; i < 12; i++)
          _gnss.setVal8(allKeys[i], 0);
        message = "RTK " + rtkMode + " Mode set. ";
      }

      if (action == "save") {
        if (_gnss.saveConfiguration())
          message += "Logged to Flash Permanently.";
        else
          message += "Flash Save Failed!";
      } else {
        message += "Settings applied to RAM.";
      }
    } else {
      success = false;
      message = "Failed to initialize GNSS with new port/baud.";
    }
  } else {
    success = false;
    message = "No config provided.";
  }

  String resp = getAlertMsg(message, success) + "<br><a href='/'>Go Back</a>";
  _server.send(200, "text/html", getHtmlTemplate(resp));
}

String WebConfig::getStatusDisplay() {
  bool connected = _gnss.isConnected();
  String status = "<h3>Device Status</h3>";
  status += "<p>GNSS: " +
            String(connected ? "<span style='color:green'>CONNECTED</span>"
                             : "<span style='color:red'>DISCONNECTED</span>") +
            "</p>";

  if (connected) {
    long lat = _gnss.getLatitude();
    long lon = _gnss.getLongitude();
    byte fixType = _gnss.getFixType();
    byte SIV = _gnss.getSIV();

    String fixStr = "No Fix";
    if (fixType == 3)
      fixStr = "3D Fix";
    else if (fixType == 4)
      fixStr = "GNSS + Dead Reckoning";
    else if (fixType == 5)
      fixStr = "Time Only";

    // Carrier solution status (RTK)
    byte carrierSolution = _gnss.getCarrierSolutionType();
    if (carrierSolution == 1)
      fixStr += " (RTK Float)";
    else if (carrierSolution == 2)
      fixStr += " (RTK Fixed)";

    status += "<ul>";
    status += "<li>Fix Type: " + fixStr + "</li>";
    status += "<li>Satellites: " + String(SIV) + "</li>";
    status += "<li>Lat: " + String(lat / 10000000.0, 7) + "</li>";
    status += "<li>Lon: " + String(lon / 10000000.0, 7) + "</li>";
    status += "</ul>";

    // Survey-In status if applicable
    if (_prefs.getString("rtkMode") == "SurveyIn") {
      status += "<h4>Survey-In Progress</h4>";
      status += "<ul>";
      status +=
          "<li>Active: " + String(_gnss.getSurveyInActive() ? "Yes" : "No") +
          "</li>";
      status +=
          "<li>Valid: " + String(_gnss.getSurveyInValid() ? "Yes" : "No") +
          "</li>";
      status +=
          "<li>Observation: " + String(_gnss.getSurveyInObservationTime()) +
          "s</li>";
      status += "<li>Accuracy: " +
                String(_gnss.getSurveyInMeanAccuracy() / 1000.0, 2) + "m</li>";
      status += "</ul>";
    }
  }
  return status;
}

void WebConfig::handleNotFound() {
  _server.send(404, "text/plain", "404: Not Found");
}

String WebConfig::getHtmlTemplate(const String &body) {
  return "<!DOCTYPE html><html><head><meta name='viewport' "
         "content='width=device-width, initial-scale=1'><title>GNSS "
         "Setup</title>"
         "<style>body{font-family: Arial, sans-serif; margin: 20px;} select, "
         "input{padding:5px; margin-top:5px;}</style></head><body>" +
         body + "</body></html>";
}

String WebConfig::getAlertMsg(const String &msg, bool isSuccess) {
  String color = isSuccess ? "green" : "red";
  return "<div style='padding: 10px; color: white; background-color: " + color +
         ";'>" + msg + "</div>";
}
