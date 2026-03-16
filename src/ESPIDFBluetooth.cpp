#include "ESPIDFBluetooth.h"
#include "Config.h"
#include "PairingManager.h"
#include "esp_bt_device.h"
#include "nvs_flash.h"
#include <cstring>

// Global pointer for callback access
static ESPIDFBluetooth *g_espBt = nullptr;
static PairingManager *g_pairingMgr = nullptr;
static volatile bool g_sppReady = false;

// ========== RingBuffer Implementation ==========

RingBuffer::RingBuffer(size_t size)
    : bufSize(size), head(0), tail(0), count(0) {
  buffer = new uint8_t[bufSize];
}

RingBuffer::~RingBuffer() { delete[] buffer; }

bool RingBuffer::push(uint8_t byte) {
  if (count >= bufSize)
    return false;
  buffer[head] = byte;
  head = (head + 1) % bufSize;
  count++;
  return true;
}

bool RingBuffer::pop(uint8_t &byte) {
  if (count == 0)
    return false;
  byte = buffer[tail];
  tail = (tail + 1) % bufSize;
  count--;
  return true;
}

size_t RingBuffer::pushBulk(const uint8_t *data, size_t len) {
  size_t pushed = 0;
  for (size_t i = 0; i < len && count < bufSize; i++) {
    buffer[head] = data[i];
    head = (head + 1) % bufSize;
    count++;
    pushed++;
  }
  return pushed;
}

int RingBuffer::available() { return count; }

void RingBuffer::clear() {
  head = 0;
  tail = 0;
  count = 0;
}

// ========== ESPIDFBluetooth Implementation ==========

ESPIDFBluetooth::ESPIDFBluetooth()
    : initialized(false), connected(false), sppHandle(0), pairingMgr(nullptr) {
  g_espBt = this;
}

ESPIDFBluetooth::~ESPIDFBluetooth() {
  if (initialized) {
    end();
  }
}

bool ESPIDFBluetooth::begin(const char *deviceName) {
  if (initialized)
    return true;

  Serial.println("[BT] Starting stack...");

  // Use Arduino's btStart() - it handles controller init more reliably
  if (!btStart()) {
    Serial.println("[BT] ✗ btStart failed");
    return false;
  }

  esp_bluedroid_status_t status = esp_bluedroid_get_status();
  if (status == ESP_BLUEDROID_STATUS_UNINITIALIZED) {
    if (esp_bluedroid_init() != ESP_OK) {
      Serial.println("[BT] ✗ esp_bluedroid_init failed");
      return false;
    }
  }

  if (status != ESP_BLUEDROID_STATUS_ENABLED) {
    if (esp_bluedroid_enable() != ESP_OK) {
      Serial.println("[BT] ✗ esp_bluedroid_enable failed");
      return false;
    }
  }

  // Register callbacks
  esp_bt_gap_register_callback(gapCallback);
  esp_spp_register_callback(sppCallback);

  // Initialize SPP
  g_sppReady = false;
  if (esp_spp_init(ESP_SPP_MODE_CB) != ESP_OK) {
    Serial.println("[BT] ✗ esp_spp_init failed");
    return false;
  }

  // Wait for SPP to be ready
  for (int i = 0; i < 20 && !g_sppReady; i++) {
    delay(100);
  }

  if (!g_sppReady) {
    Serial.println("[BT] ✗ SPP initialization timed out");
    return false;
  }

  // Set device name
  esp_bt_dev_set_device_name(deviceName);

  // Set scan mode: connectable and discoverable
  esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_GENERAL_DISCOVERABLE);

  initialized = true;
  Serial.printf("[BT] Stack ready. Name: %s\n", deviceName);
  return true;
}

void ESPIDFBluetooth::end() {
  if (!initialized)
    return;

  disconnect();
  esp_spp_deinit();
  esp_bluedroid_disable();
  esp_bluedroid_deinit();
  btStop();
  initialized = false;
}

void ESPIDFBluetooth::setPairingManager(PairingManager *pm) {
  pairingMgr = pm;
  g_pairingMgr = pm;
}

void ESPIDFBluetooth::startDiscovery() {
  if (!initialized)
    return;
  Serial.println("[BT] Starting discovery...");
  esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 10, 0);
}

void ESPIDFBluetooth::stopDiscovery() {
  if (!initialized)
    return;
  Serial.println("[BT] Stopping discovery");
  esp_bt_gap_cancel_discovery();
}

bool ESPIDFBluetooth::connect(const char *remoteMac, const char *pin,
                              uint8_t channel) {
  if (!initialized || connected)
    return connected;

  currentPin = String(pin);
  if (channel == 0) {
    Serial.printf("[BT] Connecting to %s with PIN %s (SDP lookup)\n", remoteMac,
                  pin);
  } else {
    Serial.printf("[BT] Connecting to %s with PIN %s on channel %d\n",
                  remoteMac, pin, channel);
  }

  esp_bd_addr_t bda;
  if (!macStringToAddr(remoteMac, bda)) {
    Serial.println("[BT] ✗ Invalid MAC address format");
    return false;
  }

  // Use SEC_NONE - most GPS receivers (u-blox, etc.) don't support
  // authentication
  esp_err_t ret =
      esp_spp_connect(ESP_SPP_SEC_NONE, ESP_SPP_ROLE_MASTER, channel, bda);
  if (ret != ESP_OK) {
    Serial.printf("[BT] ✗ SPP connect failed: 0x%x\n", ret);
    return false;
  }

  Serial.println("[BT] Connection request sent...");
  return true;
}

void ESPIDFBluetooth::disconnect() {
  if (connected && sppHandle != 0) {
    esp_spp_disconnect(sppHandle);
    connected = false;
    sppHandle = 0;
    rxBuffer.clear();
    Serial.println("[BT] Disconnected");
  }
}

bool ESPIDFBluetooth::isConnected() { return connected; }
int ESPIDFBluetooth::available() { return rxBuffer.available(); }

int ESPIDFBluetooth::read() {
  uint8_t b;
  return rxBuffer.pop(b) ? b : -1;
}

size_t ESPIDFBluetooth::readBytes(uint8_t *buffer, size_t length) {
  size_t count = 0;
  while (count < length && rxBuffer.available() > 0) {
    uint8_t b;
    if (rxBuffer.pop(b))
      buffer[count++] = b;
    else
      break;
  }
  return count;
}

size_t ESPIDFBluetooth::write(const uint8_t *data, size_t length) {
  if (!connected || sppHandle == 0)
    return 0;
  esp_spp_write(sppHandle, length, (uint8_t *)data);
  return length;
}

// ========== Bit and string helpers ==========

bool ESPIDFBluetooth::macStringToAddr(const char *macStr, esp_bd_addr_t bda) {
  int values[6];
  if (sscanf(macStr, "%x:%x:%x:%x:%x:%x", &values[0], &values[1], &values[2],
             &values[3], &values[4], &values[5]) == 6) {
    for (int i = 0; i < 6; i++) {
      bda[i] = (uint8_t)values[i];
    }
    return true;
  }
  return false;
}

// ========== GAP Callbacks ==========

void ESPIDFBluetooth::gapCallback(esp_bt_gap_cb_event_t event,
                                  esp_bt_gap_cb_param_t *param) {
  switch (event) {
  case ESP_BT_GAP_DISC_RES_EVT: {
    String devName = "";
    int rssi = -127;
    esp_bd_addr_t bda;
    memcpy(bda, param->disc_res.bda, 6);

    for (int i = 0; i < param->disc_res.num_prop; i++) {
      if (param->disc_res.prop[i].type == ESP_BT_GAP_DEV_PROP_EIR) {
        // Parse name from EIR
        uint8_t *eir = (uint8_t *)param->disc_res.prop[i].val;
        int len = param->disc_res.prop[i].len;
        int pos = 0;
        while (pos < len) {
          int fieldLen = eir[pos];
          if (fieldLen == 0)
            break;
          uint8_t fieldType = eir[pos + 1];
          if (fieldType == 0x09 || fieldType == 0x08) { // Name
            char name[64];
            int nameLen = min(fieldLen - 1, 63);
            memcpy(name, &eir[pos + 2], nameLen);
            name[nameLen] = '\0';
            devName = String(name);
          }
          pos += fieldLen + 1;
        }
      } else if (param->disc_res.prop[i].type == ESP_BT_GAP_DEV_PROP_RSSI) {
        rssi = *(int8_t *)param->disc_res.prop[i].val;
      } else if (param->disc_res.prop[i].type == ESP_BT_GAP_DEV_PROP_BDNAME) {
        char name[64];
        int nameLen = min(param->disc_res.prop[i].len, 63);
        memcpy(name, param->disc_res.prop[i].val, nameLen);
        name[nameLen] = '\0';
        devName = String(name);
      }
    }

    char addrStr[18];
    sprintf(addrStr, "%02X:%02X:%02X:%02X:%02X:%02X", bda[0], bda[1], bda[2],
            bda[3], bda[4], bda[5]);

    if (g_pairingMgr) {
      g_pairingMgr->addDiscoveredDevice(String(devName), String(addrStr), rssi);
    }

    // If name is empty, request it
    if (devName.length() == 0) {
      esp_bt_gap_read_remote_name(bda);
    }
    break;
  }

  case ESP_BT_GAP_READ_REMOTE_NAME_EVT:
    if (param->read_rmt_name.stat == ESP_BT_STATUS_SUCCESS) {
      char addrStr[18];
      sprintf(addrStr, "%02X:%02X:%02X:%02X:%02X:%02X",
              param->read_rmt_name.bda[0], param->read_rmt_name.bda[1],
              param->read_rmt_name.bda[2], param->read_rmt_name.bda[3],
              param->read_rmt_name.bda[4], param->read_rmt_name.bda[5]);
      if (g_pairingMgr) {
        g_pairingMgr->addDiscoveredDevice(
            String((char *)param->read_rmt_name.rmt_name), String(addrStr), 0);
      }
    }
    break;

  case ESP_BT_GAP_DISC_STATE_CHANGED_EVT:
    if (param->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STOPPED) {
      Serial.println("[BT] Discovery Stopped");
    }
    break;

  case ESP_BT_GAP_PIN_REQ_EVT:
    Serial.println("[BT] PIN request received");
    if (g_espBt) {
      esp_bt_pin_code_t pin_code;
      String pin = g_espBt->currentPin;
      int len = pin.length();
      memcpy(pin_code, pin.c_str(), len);
      esp_bt_gap_pin_reply(param->pin_req.bda, true, len, pin_code);
      Serial.printf("[BT] PIN reply sent: %s\n", pin.c_str());
    }
    break;

  case ESP_BT_GAP_AUTH_CMPL_EVT:
    if (param->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS) {
      Serial.printf("[BT] ✓ Authentication with %s succeeded\n",
                    param->auth_cmpl.device_name);
    } else {
      Serial.printf("[BT] ✗ Authentication failed: %d\n",
                    param->auth_cmpl.stat);
    }
    break;

  default:
    break;
  }
}

// ========== SPP Callbacks ==========

void ESPIDFBluetooth::sppCallback(esp_spp_cb_event_t event,
                                  esp_spp_cb_param_t *param) {
  switch (event) {
  case ESP_SPP_INIT_EVT:
    if (param->init.status == ESP_SPP_SUCCESS) {
      g_sppReady = true;
      Serial.println("[BT] ✓ SPP initialized (callback)");
    } else {
      Serial.printf("[BT] ✗ SPP init callback failed: %d\n",
                    param->init.status);
    }
    break;

  case ESP_SPP_CL_INIT_EVT:
    if (param->cl_init.status == ESP_SPP_SUCCESS) {
      Serial.printf("[BT] SPP Client Init ok. Handle: %d, SecID: %d\n",
                    param->cl_init.handle, param->cl_init.sec_id);
    } else {
      Serial.printf("[BT] ✗ SPP Client Init failed: %d\n",
                    param->cl_init.status);
    }
    break;

  case 26: // ESP_SPP_OPEN_EVT
    if (param->open.status == ESP_SPP_SUCCESS && g_espBt) {
      g_espBt->sppHandle = param->open.handle;
      g_espBt->connected = true;
      Serial.printf("[BT] SPP Open (Client). Handle: %d\n", param->open.handle);
    } else {
      Serial.printf("[BT] ✗ SPP Open failed: status=%d\n", param->open.status);
    }
    break;

  case 32: // ESP_SPP_CONG_EVT
    Serial.printf("[BT] SPP Congestion: %s, Handle: %d\n",
                  param->cong.cong ? "YES" : "NO", param->cong.handle);
    break;

  case 30: // ESP_SPP_DATA_IND_EVT
    if (g_espBt && param->data_ind.len > 0) {
      // Serial.printf("[BT] SPP Data: %d bytes\n", param->data_ind.len); //
      // REMOVED FOR PERFORMANCE
      size_t pushed =
          g_espBt->rxBuffer.pushBulk(param->data_ind.data, param->data_ind.len);
      if (pushed < param->data_ind.len) {
        Serial.printf("[BT] ⚠ Buffer overflow: %d/%d dropped\n",
                      param->data_ind.len - pushed, param->data_ind.len);
      }
    }
    break;

  case 31: // ESP_SPP_WRITE_EVT
    // Silent success for writes
    break;

  case 33: // ESP_SPP_SRV_OPEN_EVT
    if (param->srv_open.status == ESP_SPP_SUCCESS && g_espBt) {
      g_espBt->sppHandle = param->srv_open.handle;
      g_espBt->connected = true;
      Serial.printf("[BT] SPP Open (Server). Handle: %d\n",
                    param->srv_open.handle);
    }
    break;

  case 27: // ESP_SPP_CLOSE_EVT
    if (g_espBt) {
      g_espBt->connected = false;
      g_espBt->sppHandle = 0;
      g_espBt->rxBuffer.clear();
      Serial.println("[BT] SPP connection closed");
    }
    break;

  default:
    if (event != 31 && event != 33) {
      Serial.printf("[BT] SPP Event: %d\n", event);
    }
    break;
  }
}
