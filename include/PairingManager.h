#ifndef PAIRING_MANAGER_H
#define PAIRING_MANAGER_H

#include "esp_gap_bt_api.h"
#include <Arduino.h>
#include <Preferences.h>
#include <vector>

// Forward declaration
class ESPIDFBluetooth;

// Structure to hold discovered device info
struct BluetoothDevice {
  String name;
  String address; // MAC address as string (XX:XX:XX:XX:XX:XX)
  int rssi;

  BluetoothDevice() : name(""), address(""), rssi(0) {}
  BluetoothDevice(String n, String a, int r) : name(n), address(a), rssi(r) {}
};

// Gateway states
enum GatewayState {
  STATE_INIT,
  STATE_PAIRING_DISCOVERY,  // Scanning for Bluetooth devices
  STATE_PAIRING_SELECT,     // Selecting device from list
  STATE_PAIRING_PIN,        // Entering PIN
  STATE_PAIRING_CONNECTING, // Attempting to connect/pair
  STATE_BT_CONNECTING,      // Auto-connecting to known device
  STATE_RUNNING,
  STATE_ERROR
};

class PairingManager {
public:
  PairingManager();
  ~PairingManager();

  // Discovery management
  void startDiscovery();
  void stopDiscovery();
  bool isDiscovering();

  // Device list access
  int getDeviceCount();
  BluetoothDevice getDevice(int index);
  void clearDevices();

  // Pairing state
  void setSelectedDevice(int index);
  int getSelectedIndex();
  BluetoothDevice getSelectedDevice();

  // PIN management
  void setPinDigit(int position, int digit);
  int getPinDigit(int position);
  String getPinAsString();
  void resetPin();

  // NVS persistent storage (MAC + name + PIN)
  bool savePairedDevice(const String &address, const String &name);
  bool loadPairedDevice(String &address, String &name);
  bool hasPairedDevice();
  void clearPairedDevice();

  // Internal device list management (called by GAP callback)
  void addDiscoveredDevice(const String &name, const String &address, int rssi);

  void setBluetooth(ESPIDFBluetooth *bt);

private:
  ESPIDFBluetooth *espBt;
  std::vector<BluetoothDevice> devices;
  int selectedIndex;
  int pinDigits[4]; // PIN as 4 digits
  Preferences preferences;
  bool discovering;
};

#endif // PAIRING_MANAGER_H
