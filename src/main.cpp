#include "Config.h"
#include "Display.h"
#include "ESPIDFBluetooth.h"
#include "NTRIPCaster.h"
#include "NTRIPClient.h"
#include "PairingManager.h"
#include "WebConfig.h"
#include <M5StickCPlus.h>
#include <WiFi.h>

// ============================================================
// Global objects
// ============================================================
ESPIDFBluetooth espBt;
PairingManager pairingMgr;
NTRIPCaster ntripCaster(NTRIP_PORT);
Display display;
SFE_UBLOX_GNSS_SUPER myGNSS;
NTRIPClient ntripClient;
WebConfig webConfig(80, myGNSS, espBt);

// Statistics and timing
long lastReport_ms = 0;
long lastSentRTCM_ms = 0;
uint32_t totalBytesBroadcaster = 0;
uint32_t rtcmCallbackCount = 0;
String cachedRTKMode = "Disabled";

uint8_t localRTCMBuffer[512];
int localRTCMPos = 0;

void DevUBLOXGNSS::processRTCM(uint8_t incoming) {
  if (cachedRTKMode == "SurveyIn" || cachedRTKMode == "Fixed") {
    if (localRTCMPos == 0)
      lastSentRTCM_ms = millis();

    localRTCMBuffer[localRTCMPos++] = incoming;
    totalBytesBroadcaster++;
    rtcmCallbackCount++;

    // Broadcast if buffer full OR if it's been too long
    if (localRTCMPos >= sizeof(localRTCMBuffer)) {
      ntripCaster.broadcast(localRTCMBuffer, localRTCMPos);
      localRTCMPos = 0;
    }
  } else {
    // Debug: If we are receiving RTCM but mode is not Base, log it once in a
    // while
    static uint32_t lastDropLog = 0;
    if (millis() - lastDropLog > 5000) {
      Serial.printf("[RTCM] DROPPING data (Mode: %s)\n", cachedRTKMode.c_str());
      lastDropLog = millis();
    }
  }
}

void flushRTCMBuffer() {
  if (localRTCMPos > 0 && (millis() - lastSentRTCM_ms > 200)) {
    ntripCaster.broadcast(localRTCMBuffer, localRTCMPos);
    localRTCMPos = 0;
    lastSentRTCM_ms = millis();
  }
}

// ============================================================
// State machine
// ============================================================
GatewayState currentState = STATE_INIT;
String statusMessage = "";
String pairedDeviceName = "";

// ============================================================
// Data tracking
// ============================================================
uint8_t rtcmBuffer[RTCM_BUFFER_SIZE];
uint32_t totalBytesReceived = 0;
uint32_t lastBytesReceived = 0;
uint32_t lastRateUpdate = 0;
uint32_t currentBytesPerSec = 0;

// ============================================================
// UI / Pairing flow
// ============================================================
int scrollOffset = 0;
int currentPinDigit = 0;
uint32_t lastButtonPress = 0;
uint32_t discoveryStartTime = 0;
uint32_t lastClientUpdate = 0;

// ============================================================
// Reconnection
// ============================================================
uint32_t lastConnectionAttempt = 0;
int reconnectAttempts = 0;
const int MAX_RECONNECT_BEFORE_SCAN = 6; // After 30s (6 × 5s), enter pairing

// ============================================================
// Setup
// ============================================================
void setupWiFiAP() {
  Serial.println("\n[WiFi] Setting up Access Point...");

  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(AP_IP_ADDR, AP_GATEWAY, AP_SUBNET);

  bool result = WiFi.softAP(WIFI_SSID, WIFI_PASSWORD, WIFI_CHANNEL, 0,
                            WIFI_MAX_CONNECTIONS);

  if (result) {
    Serial.printf("[WiFi] ✓ AP started: %s\n", WIFI_SSID);
    Serial.printf("[WiFi]   IP: %s\n", WiFi.softAPIP().toString().c_str());
    Serial.printf("[WiFi]   Password: %s\n", WIFI_PASSWORD);
  } else {
    Serial.println("[WiFi] ✗ AP failed to start!");
  }
}

void setup() {
  // Initialize M5StickC Plus (LCD, Power, Serial)
  M5.begin(true, true, true);
  Serial.println("\n========================================");
  Serial.println("  GNSS Gateway v3.0 - Booted!");
  Serial.println("========================================");

  display.begin();

  currentState = STATE_INIT;
  statusMessage = "Initializing...";
  display.update(currentState, false, "", 0, 0, statusMessage.c_str());

  // ---- 1. Initialize Bluetooth (highest priority) ----
  statusMessage = "Init BT...";
  display.update(currentState, false, "", 0, 0, statusMessage.c_str());

  if (!espBt.begin(BT_DEVICE_NAME)) {
    Serial.println("[System] ✗ Bluetooth init FAILED");
    currentState = STATE_ERROR;
    statusMessage = "BT Init Failed";
    display.update(currentState, false, "", 0, 0, statusMessage.c_str());
    return; // setup() returns, loop() will handle error state
  }
  Serial.println("[System] ✓ BT Stack ready");

  // Link pairing manager to BT
  espBt.setPairingManager(&pairingMgr);
  pairingMgr.setBluetooth(&espBt);

  // ---- 2. Setup WiFi AP ----
  statusMessage = "Init WiFi...";
  display.update(currentState, false, "", 0, 0, statusMessage.c_str());
  setupWiFiAP();

  // ---- X. Start WebConfig ----
  statusMessage = "Init Web...";
  display.update(currentState, false, "", 0, 0, statusMessage.c_str());

  // Sync RTK Mode and force port back to Bluetooth
  {
    Preferences p;
    p.begin("gnss_cfg", false);
    p.putString("port", "Bluetooth");
    cachedRTKMode = p.getString("rtkMode", "Disabled");
    Serial.printf("[System] Initial RTK Mode: %s\n", cachedRTKMode.c_str());
    p.end();
  }

  webConfig.begin();

  // ---- 3. Start NTRIP Caster ----
  statusMessage = "Init NTRIP...";
  display.update(currentState, false, "", 0, 0, statusMessage.c_str());

  {
    Preferences p;
    p.begin("gnss_cfg", true);
    String cUser = p.getString("ntUser", "");
    String cPass = p.getString("ntPass", "");
    double bLat = p.getString("fixedLat", "0.0").toDouble();
    double bLon = p.getString("fixedLon", "0.0").toDouble();

    ntripCaster.setCredentials(cUser.c_str(), cPass.c_str());
    ntripCaster.setBasePosition(bLat, bLon);
    p.end();
  }

  ntripCaster.begin();

  // Load RTK mode immediately
  {
    Preferences p;
    p.begin("gnss_cfg", true);
    cachedRTKMode = p.getString("rtkMode", "Disabled");
    p.end();
  }

  // ---- 4. Check for previously paired device ----
  String pairedAddr, pairedName;
  if (pairingMgr.loadPairedDevice(pairedAddr, pairedName)) {
    Serial.printf("[System] Found paired device: %s (%s)\n", pairedName.c_str(),
                  pairedAddr.c_str());

    pairedDeviceName = pairedName;
    currentState = STATE_BT_CONNECTING;
    statusMessage = "Connecting to " + pairedName + "...";
    lastConnectionAttempt = millis();
    reconnectAttempts = 0;

    display.update(currentState, false, pairedName.c_str(), 0, 0,
                   statusMessage.c_str());

    // Try connecting immediately
    if (espBt.connect(pairedAddr.c_str(),
                      pairingMgr.getPinAsString().c_str())) {
      // Connection request sent (actual success confirmed in SPP callback)
      // Wait a bit for the callback
      delay(3000);

      if (espBt.isConnected()) {
        Serial.println("[System] ✓ Connected to paired device!");
        webConfig.initGNSS(); // Re-init now that we have a stream
        currentState = STATE_RUNNING;
        statusMessage = "Running";
      } else {
        Serial.println("[System] Connection pending, will retry...");
      }
    }
  } else {
    Serial.println("[System] No paired device, entering pairing mode");
    currentState = STATE_PAIRING_DISCOVERY;
    statusMessage = "Scanning...";
    pairingMgr.startDiscovery();
    discoveryStartTime = millis();
  }

  display.update(currentState, espBt.isConnected(), pairedDeviceName.c_str(), 0,
                 0, statusMessage.c_str());
  Serial.println("\n========================================");
  Serial.println("  Setup Complete - Entering Main Loop");
  Serial.println("========================================\n");
}

// ============================================================
// Main Loop
// ============================================================
void loop() {
  M5.update();
  webConfig.handleClient();

  // ---- Button handling ----
  bool btnA = M5.BtnA.wasPressed();
  bool btnB = M5.BtnB.wasPressed();
  bool btnBLong = M5.BtnB.pressedFor(1000);

  // Debounce
  if (btnA || btnB) {
    if (millis() - lastButtonPress < BUTTON_DEBOUNCE_MS) {
      btnA = false;
      btnB = false;
    } else {
      lastButtonPress = millis();
    }
  }

  // ---- State Machine ----
  switch (currentState) {

  // ================================
  // PAIRING: Discovery
  // ================================
  case STATE_PAIRING_DISCOVERY: {
    display.showPairingDiscovery(pairingMgr.getDeviceCount());

    if (millis() - discoveryStartTime > DISCOVERY_DURATION_MS) {
      pairingMgr.stopDiscovery();

      if (pairingMgr.getDeviceCount() > 0) {
        Serial.printf("[Loop] Discovery done. Found %d devices\n",
                      pairingMgr.getDeviceCount());
        currentState = STATE_PAIRING_SELECT;
        pairingMgr.setSelectedDevice(0);
        scrollOffset = 0;
      } else {
        Serial.println("[Loop] No devices found");
        currentState = STATE_ERROR;
        statusMessage = "No devices found";
      }
    }
    break;
  }

  // ================================
  // PAIRING: Device selection
  // ================================
  case STATE_PAIRING_SELECT: {
    display.showDeviceList(&pairingMgr, scrollOffset);

    // Button A: Move to next device
    if (btnA) {
      int selected = pairingMgr.getSelectedIndex();
      int count = pairingMgr.getDeviceCount();
      selected = (selected + 1) % count;
      pairingMgr.setSelectedDevice(selected);

      // Update scroll
      int maxVisible = 5;
      if (selected >= scrollOffset + maxVisible) {
        scrollOffset = selected - maxVisible + 1;
      } else if (selected < scrollOffset) {
        scrollOffset = selected;
      }
    }

    // Button B short: Select device → go to PIN entry
    if (btnB && !btnBLong) {
      BluetoothDevice selected = pairingMgr.getSelectedDevice();
      Serial.printf("[Loop] Selected: %s (%s)\n", selected.name.c_str(),
                    selected.address.c_str());
      currentState = STATE_PAIRING_PIN;
      pairingMgr.resetPin(); // Loads saved PIN or defaults to 1234
      currentPinDigit = 0;
    }

    // Button B long: Rescan
    if (btnBLong) {
      Serial.println("[Loop] Rescanning...");
      pairingMgr.clearDevices();
      pairingMgr.startDiscovery();
      discoveryStartTime = millis();
      currentState = STATE_PAIRING_DISCOVERY;
    }
    break;
  }

  // ================================
  // PAIRING: PIN entry
  // ================================
  case STATE_PAIRING_PIN: {
    BluetoothDevice selected = pairingMgr.getSelectedDevice();
    int pinDigits[4];
    for (int i = 0; i < 4; i++) {
      pinDigits[i] = pairingMgr.getPinDigit(i);
    }
    display.showPinEntry(selected.name.c_str(), pinDigits, currentPinDigit);

    // Button A: Increment current digit
    if (btnA) {
      int digit = pairingMgr.getPinDigit(currentPinDigit);
      digit = (digit + 1) % 10;
      pairingMgr.setPinDigit(currentPinDigit, digit);
    }

    // Button B short: Move to next digit
    if (btnB && !btnBLong) {
      currentPinDigit = (currentPinDigit + 1) % 4;
    }

    // Button B long: Confirm PIN and attempt connection
    if (btnBLong) {
      String pin = pairingMgr.getPinAsString();
      Serial.printf("[Loop] Connecting with PIN: %s\n", pin.c_str());

      currentState = STATE_PAIRING_CONNECTING;
      display.showPairingStatus("Connecting...", true);
      delay(500);

      if (espBt.connect(selected.address.c_str(), pin.c_str(), 0)) {
        // --- Stage 1: Try with SDP lookup (channel 0) ---
        Serial.println("[Loop] Level 1: Connection requested (SDP)...");
        unsigned long waitStart = millis();
        bool success = false;
        while (millis() - waitStart < 10000) {
          if (espBt.isConnected()) {
            success = true;
            break;
          }
          delay(100);
        }

        // --- Stage 2: Fallback to fixed channel 1 ---
        if (!success) {
          Serial.println(
              "[Loop] Level 1 timeout. Level 2: Retrying direct channel 1...");
          espBt.disconnect(); // Clear any pending attempt
          delay(500);
          if (espBt.connect(selected.address.c_str(), pin.c_str(), 1)) {
            waitStart = millis();
            while (millis() - waitStart < 10000) {
              if (espBt.isConnected()) {
                success = true;
                break;
              }
              delay(100);
            }
          }
        }

        if (success) {
          Serial.println("[Loop] ✓✓✓ Connection successful!");

          // Save to NVS (including PIN)
          pairingMgr.savePairedDevice(selected.address, selected.name);
          pairedDeviceName = selected.name;

          display.showPairingStatus("Paired!", true);
          delay(2000);

          webConfig.initGNSS(); // Initialize GNSS now that we paired
          currentState = STATE_RUNNING;
          statusMessage = "Running";
        } else {
          Serial.println("[Loop] ✗ Connection timed out (all levels)");
          display.showPairingStatus("Timeout!", false);
          delay(2000);
          currentState = STATE_PAIRING_SELECT;
        }
      } else {
        Serial.println("[Loop] ✗ Connection request failed");
        display.showPairingStatus("Failed!", false);
        delay(2000);
        currentState = STATE_PAIRING_SELECT;
      }
    }
    break;
  }

  // ================================
  // Auto-reconnecting to known device
  // ================================
  case STATE_BT_CONNECTING: {
    if (espBt.isConnected()) {
      Serial.println("[Loop] ✓ Reconnected!");
      webConfig.initGNSS(); // Re-init GNSS now that BT stream is alive
      currentState = STATE_RUNNING;
      statusMessage = "Running";
      reconnectAttempts = 0;
      break;
    }

    if (millis() - lastConnectionAttempt > RECONNECT_INTERVAL_MS) {
      reconnectAttempts++;
      Serial.printf("[Loop] Reconnect attempt %d/%d\n", reconnectAttempts,
                    MAX_RECONNECT_BEFORE_SCAN);

      if (reconnectAttempts >= MAX_RECONNECT_BEFORE_SCAN) {
        Serial.println("[Loop] Max reconnect attempts, entering pairing mode");
        currentState = STATE_PAIRING_DISCOVERY;
        pairingMgr.clearDevices();
        pairingMgr.startDiscovery();
        discoveryStartTime = millis();
        reconnectAttempts = 0;
        break;
      }

      String pairedAddr, pairedName;
      if (pairingMgr.loadPairedDevice(pairedAddr, pairedName)) {
        // Alternate between channel 0 (SDP) and channel 1 (Direct)
        uint8_t channel = (reconnectAttempts % 2 == 0) ? 0 : 1;
        espBt.connect(pairedAddr.c_str(), pairingMgr.getPinAsString().c_str(),
                      channel);
      }
      lastConnectionAttempt = millis();
    }

    display.update(currentState, false, pairedDeviceName.c_str(),
                   ntripCaster.getClientCount(), 0, "Reconnecting...");
    break;
  }

  // ================================
  // RUNNING: Normal operation
  // ================================
  case STATE_RUNNING: {
    // Check connection
    if (!espBt.isConnected()) {
      Serial.println("[Loop] Lost BT connection");
      currentState = STATE_BT_CONNECTING;
      statusMessage = "Reconnecting...";
      lastConnectionAttempt = millis();
      reconnectAttempts = 0;
      break;
    }

    // --- 1. Update GNSS (Processes I2C/Serial/BT incoming data) ---
    myGNSS.checkUblox();
    myGNSS.checkCallbacks();

    // --- 2. Handle RTK Modes ---
    static uint32_t lastPrefCheck = 0;
    if (millis() - lastPrefCheck > 2000) {
      Preferences p;
      p.begin("gnss_cfg", true); // Matches WebConfig namespace
      String newMode = p.getString("rtkMode", "Disabled");
      if (newMode != cachedRTKMode) {
        Serial.printf("[RTK] Mode change: %s -> %s\n", cachedRTKMode.c_str(),
                      newMode.c_str());
        cachedRTKMode = newMode;
        if (cachedRTKMode == "Rover") {
          String host = p.getString("ntHost", "");
          uint16_t port = p.getString("ntPort", "2101").toInt();
          String mount = p.getString("ntMount", "");
          String user = p.getString("ntUser", "");
          String pass = p.getString("ntPass", "");
          ntripClient.begin(host.c_str(), port, mount.c_str(), user.c_str(),
                            pass.c_str());
        } else {
          ntripClient.stop();
        }
      }
      p.end();
      lastPrefCheck = millis();
    }

    // --- 3. Forward Data based on mode ---
    static unsigned long lastDataTime = millis();
    if (cachedRTKMode == "Rover") {
      ntripClient.update();
      if (ntripClient.available()) {
        uint8_t buf[128]; // Reduced from 512 to avoid overflowing SPP TX buffer
        int read = ntripClient.read(buf, sizeof(buf));
        if (read > 0) {
          myGNSS.pushRawData(buf, read);
          totalBytesReceived += read;
          lastDataTime = millis();
        }
      }
    } else if (cachedRTKMode == "SurveyIn" || cachedRTKMode == "Fixed") {
      flushRTCMBuffer();
      totalBytesReceived = totalBytesBroadcaster;
      if (totalBytesReceived > 0)
        lastDataTime = millis();
    }

    // --- 4. Handle NTRIP Caster (Local clients) ---
    ntripCaster.handleClients();

    // Update data rate every second
    if (millis() - lastRateUpdate >= 1000) {
      currentBytesPerSec = totalBytesReceived - lastBytesReceived;
      lastBytesReceived = totalBytesReceived;
      lastRateUpdate = millis();
    }

    // Button B long press: Enter pairing mode
    if (btnBLong) {
      Serial.println("[Loop] User requested re-pairing");
      espBt.disconnect();
      pairingMgr.clearDevices();
      pairingMgr.startDiscovery();
      discoveryStartTime = millis();
      currentState = STATE_PAIRING_DISCOVERY;
      break;
    }

    // Update display
    display.update(currentState, true, pairedDeviceName.c_str(),
                   ntripCaster.getClientCount(), currentBytesPerSec,
                   statusMessage.c_str());
    break;
  }

  // ================================
  // ERROR state
  // ================================
  case STATE_ERROR: {
    display.update(currentState, false, "", 0, 0, statusMessage.c_str());
    if (btnBLong) {
      Serial.println("[Loop] Retrying...");
      currentState = STATE_PAIRING_DISCOVERY;
      pairingMgr.clearDevices();
      pairingMgr.startDiscovery();
      discoveryStartTime = millis();
    }
    break;
  }

  default:
    break;
  }

  // Flush RTCM buffer periodically
  if (localRTCMPos > 0 && millis() - lastSentRTCM_ms > 200) {
    ntripCaster.broadcast(localRTCMBuffer, localRTCMPos);
    localRTCMPos = 0;
    lastSentRTCM_ms = millis();
  }

  // Heartbeat every 5s
  static uint32_t lastHeartbeat = 0;
  if (millis() - lastHeartbeat > 5000) {
    // Sync RTK mode from NVS periodically
    {
      Preferences p;
      p.begin("gnss_cfg", true);
      cachedRTKMode = p.getString("rtkMode", "Disabled");
      p.end();
    }

    String pAddr, pName;
    pairingMgr.loadPairedDevice(pAddr, pName);

    // Get SIV (Satellites In View) for debug
    uint8_t siv = myGNSS.getSIV();

    // Check GNSS connection + port for diagnostics
    Preferences pp;
    pp.begin("gnss_cfg", true);
    String gnssPort = pp.getString("port", "I2C");
    pp.end();

    Serial.printf(
        "[Loop] Heartbeat. Mode:%s SIV:%d BT:%d GNSS:%d Port:%s "
        "Clients:%d TotalRX:%d BroadcasterBytes:%d RTCMCalls:%d "
        "Peer:%s (%s)\n",
        cachedRTKMode.c_str(), siv, espBt.isConnected(), myGNSS.isConnected(),
        gnssPort.c_str(), ntripCaster.getClientCount(), totalBytesReceived,
        totalBytesBroadcaster, rtcmCallbackCount, pName.c_str(), pAddr.c_str());
    lastHeartbeat = millis();
  }

  // Small delay to prevent watchdog issues
  delay(10);
}
