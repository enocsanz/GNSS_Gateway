#include "PairingManager.h"
#include "ESPIDFBluetooth.h"

PairingManager::PairingManager()
    : espBt(nullptr), selectedIndex(0), discovering(false) {
  // Initialize PIN to default 1234
  pinDigits[0] = 1;
  pinDigits[1] = 2;
  pinDigits[2] = 3;
  pinDigits[3] = 4;
}

PairingManager::~PairingManager() { preferences.end(); }

void PairingManager::setBluetooth(ESPIDFBluetooth *bt) { espBt = bt; }

void PairingManager::startDiscovery() {
  Serial.println("[Pairing] Starting discovery...");
  clearDevices();
  discovering = true;

  if (espBt) {
    espBt->startDiscovery();
  } else {
    Serial.println("[Pairing] ✗ No BT back-end set!");
    discovering = false;
  }
}

void PairingManager::stopDiscovery() {
  Serial.println("[Pairing] Stopping discovery");
  if (espBt)
    espBt->stopDiscovery();
  discovering = false;
}

bool PairingManager::isDiscovering() { return discovering; }

int PairingManager::getDeviceCount() { return devices.size(); }

BluetoothDevice PairingManager::getDevice(int index) {
  if (index >= 0 && index < (int)devices.size()) {
    return devices[index];
  }
  return BluetoothDevice();
}

void PairingManager::clearDevices() {
  devices.clear();
  selectedIndex = 0;
}

void PairingManager::setSelectedDevice(int index) {
  if (index >= 0 && index < (int)devices.size()) {
    selectedIndex = index;
    Serial.printf("[Pairing] Selected device %d: %s\n", index,
                  devices[index].name.c_str());
  }
}

int PairingManager::getSelectedIndex() { return selectedIndex; }

BluetoothDevice PairingManager::getSelectedDevice() {
  return getDevice(selectedIndex);
}

void PairingManager::setPinDigit(int position, int digit) {
  if (position >= 0 && position < 4 && digit >= 0 && digit <= 9) {
    pinDigits[position] = digit;
  }
}

int PairingManager::getPinDigit(int position) {
  if (position >= 0 && position < 4) {
    return pinDigits[position];
  }
  return 0;
}

String PairingManager::getPinAsString() {
  char pin[5];
  sprintf(pin, "%d%d%d%d", pinDigits[0], pinDigits[1], pinDigits[2],
          pinDigits[3]);
  return String(pin);
}

void PairingManager::resetPin() {
  // Try to load saved PIN, otherwise default to 1234
  preferences.begin("bt-pairing", true);
  String savedPin = preferences.getString("paired_pin", "1234");
  preferences.end();

  for (int i = 0; i < 4 && i < (int)savedPin.length(); i++) {
    pinDigits[i] = savedPin.charAt(i) - '0';
  }
}

bool PairingManager::savePairedDevice(const String &address,
                                      const String &name) {
  preferences.begin("bt-pairing", false);
  bool success = preferences.putString("paired_addr", address) > 0;
  success &= preferences.putString("paired_name", name) > 0;
  success &= preferences.putString("paired_pin", getPinAsString()) > 0;
  success &= preferences.putBool("has_paired", true);
  preferences.end();

  if (success) {
    Serial.printf("[Pairing] ✓ Saved: %s (%s) PIN: %s\n", name.c_str(),
                  address.c_str(), getPinAsString().c_str());
  } else {
    Serial.println("[Pairing] ✗ Failed to save paired device");
  }
  return success;
}

bool PairingManager::loadPairedDevice(String &address, String &name) {
  preferences.begin("bt-pairing", true); // Read-only

  if (!preferences.getBool("has_paired", false)) {
    preferences.end();
    return false;
  }

  address = preferences.getString("paired_addr", "");
  name = preferences.getString("paired_name", "");

  // Load saved PIN into pinDigits
  String savedPin = preferences.getString("paired_pin", "1234");
  for (int i = 0; i < 4 && i < (int)savedPin.length(); i++) {
    pinDigits[i] = savedPin.charAt(i) - '0';
  }

  preferences.end();

  if (address.length() > 0) {
    Serial.printf("[Pairing] Loaded: %s (%s) PIN: %s\n", name.c_str(),
                  address.c_str(), getPinAsString().c_str());
    return true;
  }

  return false;
}

bool PairingManager::hasPairedDevice() {
  preferences.begin("bt-pairing", true);
  bool hasPaired = preferences.getBool("has_paired", false);
  preferences.end();
  return hasPaired;
}

void PairingManager::clearPairedDevice() {
  preferences.begin("bt-pairing", false);
  preferences.clear();
  preferences.end();
  Serial.println("[Pairing] Cleared paired device from storage");
}

void PairingManager::addDiscoveredDevice(const String &name,
                                         const String &address, int rssi) {
  // Check if device already exists (by address)
  for (auto &dev : devices) {
    if (dev.address == address) {
      // Update name if we now have a real name and before we only had a
      // placeholder
      if (name.length() > 0 && dev.name.startsWith("Device (")) {
        dev.name = name;
        Serial.printf("[Pairing] Updated name: %s (%s)\n", name.c_str(),
                      address.c_str());
      }
      return;
    }
  }

  // Add new device
  if (name.length() == 0) {
    String nameless = "Device (" + address.substring(12) + ")";
    devices.push_back(BluetoothDevice(nameless, address, rssi));
    Serial.printf("[Pairing] Found: %s RSSI: %d\n", address.c_str(), rssi);
  } else {
    devices.push_back(BluetoothDevice(name, address, rssi));
    Serial.printf("[Pairing] Found: %s (%s) RSSI: %d\n", name.c_str(),
                  address.c_str(), rssi);
  }
}
