#ifndef ESPIDF_BLUETOOTH_H
#define ESPIDF_BLUETOOTH_H

#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_spp_api.h"
#include <Arduino.h>

// Forward declaration
class PairingManager;

// Simple ring buffer for received SPP data
class RingBuffer {
public:
  RingBuffer(size_t size = 4096);
  ~RingBuffer();

  bool push(uint8_t byte);
  bool pop(uint8_t &byte);
  size_t pushBulk(const uint8_t *data, size_t len);
  int available();
  void clear();

private:
  uint8_t *buffer;
  size_t bufSize;
  volatile size_t head;
  volatile size_t tail;
  volatile size_t count;
};

class ESPIDFBluetooth : public Stream {
public:
  ESPIDFBluetooth();
  ~ESPIDFBluetooth();

  // Initialization
  bool begin(const char *deviceName);
  void end();

  // Connection management
  bool connect(const char *remoteMac, const char *pin, uint8_t channel = 0);
  void disconnect();
  bool isConnected();

  // Stream overrides
  int available() override;
  int read() override;
  int peek() override { return -1; }
  void flush() override {}
  size_t write(uint8_t data) override { return write(&data, 1); }
  size_t write(const uint8_t *data, size_t length) override;
  size_t readBytes(uint8_t *buffer, size_t length);

  // Discovery control
  void startDiscovery();
  void stopDiscovery();
  bool isDiscovering() { return discovering; }

  // Pairing manager integration
  void setPairingManager(PairingManager *pairingMgr);

  // Callbacks (must be static for C API)
  static void gapCallback(esp_bt_gap_cb_event_t event,
                          esp_bt_gap_cb_param_t *param);
  static void sppCallback(esp_spp_cb_event_t event, esp_spp_cb_param_t *param);

private:
  bool initialized;
  bool connected;
  bool discovering;
  uint32_t sppHandle;
  String deviceName;
  String currentPin;
  RingBuffer rxBuffer;
  PairingManager *pairingMgr;

  // Helper to convert MAC string to esp_bd_addr_t
  static bool macStringToAddr(const char *macStr, esp_bd_addr_t addr);
};

#endif // ESPIDF_BLUETOOTH_H
