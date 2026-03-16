#ifndef DISPLAY_H
#define DISPLAY_H

#include "Config.h"
#include "PairingManager.h"
#include <M5StickCPlus.h>

enum DisplayScreen {
  SCREEN_NONE,
  SCREEN_MAIN,
  SCREEN_DISCOVERY,
  SCREEN_DEVICE_LIST,
  SCREEN_PIN_ENTRY,
  SCREEN_PAIRING_STATUS
};

class Display {
public:
  Display();

  void begin();

  // Normal gateway display
  void update(GatewayState state, bool btConnected, const char *btDeviceName,
              int clientCount, uint32_t bytesPerSec,
              const char *statusMsg = "");

  // Pairing mode displays
  void showPairingDiscovery(int deviceCount);
  void showDeviceList(PairingManager *pairingMgr, int scrollOffset);
  void showPinEntry(const char *deviceName, int pinDigits[4], int currentDigit);
  void showPairingStatus(const char *message, bool success);

private:
  uint32_t lastUpdate;
  bool activityIndicator;
  DisplayScreen currentScreen;

  void switchScreen(DisplayScreen newScreen);
  void clearLine(int y, int height = 16);
  void drawCenteredText(const char *text, int y, uint16_t color);
  void drawCenteredText(const char *text, int y, uint16_t color, int textSize);
};

#endif // DISPLAY_H
