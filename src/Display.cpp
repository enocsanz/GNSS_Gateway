#include "Display.h"

Display::Display()
    : lastUpdate(0), activityIndicator(false), currentScreen(SCREEN_NONE) {}

void Display::begin() {
  M5.Lcd.setRotation(DISPLAY_ROTATION);
  M5.Lcd.fillScreen(BLACK);
  M5.Lcd.setTextSize(2);
  M5.Lcd.setTextColor(WHITE, BLACK);
}

void Display::switchScreen(DisplayScreen newScreen) {
  if (currentScreen != newScreen) {
    M5.Lcd.fillScreen(BLACK);
    currentScreen = newScreen;
  }
}

void Display::clearLine(int y, int height) {
  M5.Lcd.fillRect(0, y, M5.Lcd.width(), height, BLACK);
}

void Display::update(GatewayState state, bool btConnected,
                     const char *btDeviceName, int clientCount,
                     uint32_t bytesPerSec, const char *statusMsg) {
  uint32_t now = millis();
  if (now - lastUpdate < DISPLAY_UPDATE_MS) {
    return;
  }
  lastUpdate = now;

  switchScreen(SCREEN_MAIN);

  // ---- Title ----
  M5.Lcd.setTextSize(2);
  M5.Lcd.setTextColor(TFT_CYAN, BLACK);
  M5.Lcd.setCursor(5, 2);
  M5.Lcd.print("GNSS Gateway    ");

  // ---- Bluetooth Status ----
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor(5, 24);
  M5.Lcd.setTextColor(WHITE, BLACK);
  M5.Lcd.print("BT:");
  if (btConnected) {
    M5.Lcd.setTextColor(GREEN, BLACK);
    M5.Lcd.print("OK              ");
    if (btDeviceName && strlen(btDeviceName) > 0) {
      M5.Lcd.setTextColor(TFT_CYAN, BLACK);
      M5.Lcd.setCursor(5, 44);
      String name = String(btDeviceName);
      if (name.length() > 18)
        name = name.substring(0, 15) + "..";
      M5.Lcd.print(name);
      // Pad to clear old text
      int pad = 18 - name.length();
      for (int i = 0; i < pad; i++)
        M5.Lcd.print(" ");
    }
  } else {
    M5.Lcd.setTextColor(RED, BLACK);
    if (state == STATE_BT_CONNECTING) {
      M5.Lcd.print("Reconn..        ");
    } else {
      M5.Lcd.print("OFF             ");
    }
    clearLine(44, 16);
  }

  // ---- WiFi / NTRIP Info ----
  int yPos = btConnected && btDeviceName && strlen(btDeviceName) > 0 ? 64 : 48;
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor(5, yPos);
  M5.Lcd.setTextColor(WHITE, BLACK);
  M5.Lcd.print("IP:");
  M5.Lcd.setTextColor(GREEN, BLACK);
  M5.Lcd.print("192.168.4.1  ");
  yPos += 20;

  // ---- Clients + Rate ----
  M5.Lcd.setCursor(5, yPos);
  M5.Lcd.setTextColor(WHITE, BLACK);
  M5.Lcd.print("C:");
  if (clientCount > 0) {
    M5.Lcd.setTextColor(GREEN, BLACK);
  } else {
    M5.Lcd.setTextColor(TFT_ORANGE, BLACK);
  }
  M5.Lcd.print(clientCount);

  M5.Lcd.setTextColor(WHITE, BLACK);
  M5.Lcd.print(" R:");
  if (bytesPerSec > 0) {
    M5.Lcd.setTextColor(GREEN, BLACK);
    if (bytesPerSec >= 1024) {
      M5.Lcd.printf("%.1fKB", bytesPerSec / 1024.0);
    } else {
      M5.Lcd.printf("%dB", bytesPerSec);
    }
    activityIndicator = !activityIndicator;
    if (activityIndicator)
      M5.Lcd.print("*");
  } else {
    M5.Lcd.setTextColor(TFT_ORANGE, BLACK);
    M5.Lcd.print("0B");
  }
  M5.Lcd.print("       "); // Clear trailing old text

  // ---- State indicator at bottom ----
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor(5, M5.Lcd.height() - 18);
  switch (state) {
  case STATE_INIT:
    M5.Lcd.setTextColor(TFT_DARKGREY, BLACK);
    M5.Lcd.print("INIT              ");
    break;
  case STATE_BT_CONNECTING:
    M5.Lcd.setTextColor(YELLOW, BLACK);
    M5.Lcd.print("CONNECTING...     ");
    break;
  case STATE_RUNNING:
    M5.Lcd.setTextColor(GREEN, BLACK);
    M5.Lcd.print("RUN ");
    M5.Lcd.setTextColor(TFT_DARKGREY, BLACK);
    M5.Lcd.print("B:Pair      ");
    break;
  case STATE_ERROR:
    M5.Lcd.setTextColor(RED, BLACK);
    M5.Lcd.print("ERR ");
    M5.Lcd.setTextColor(TFT_DARKGREY, BLACK);
    M5.Lcd.print("B:Retry     ");
    break;
  default:
    break;
  }
}

// ========== Pairing Screens ==========

void Display::showPairingDiscovery(int deviceCount) {
  uint32_t now = millis();
  if (now - lastUpdate < 200)
    return;
  lastUpdate = now;

  switchScreen(SCREEN_DISCOVERY);

  drawCenteredText("BT Pairing  ", 5, TFT_CYAN, 2);

  // Animated dots
  static int dots = 0;
  dots = (dots + 1) % 4;
  char dotStr[20];
  sprintf(dotStr, "Scanning%-4.*s", dots + 1, "....");
  drawCenteredText(dotStr, 35, WHITE, 2);

  char msg[32];
  sprintf(msg, "Found: %d ", deviceCount);
  drawCenteredText(msg, 65, YELLOW, 3);

  drawCenteredText("Please wait.. ", 105, TFT_DARKGREY, 2);
}

void Display::showDeviceList(PairingManager *pairingMgr, int scrollOffset) {
  switchScreen(SCREEN_DEVICE_LIST);

  // Header
  M5.Lcd.setTextSize(2);
  M5.Lcd.setTextColor(TFT_CYAN, BLACK);
  M5.Lcd.setCursor(5, 2);
  M5.Lcd.print("Select:          ");

  int deviceCount = pairingMgr->getDeviceCount();
  int selected = pairingMgr->getSelectedIndex();

  if (deviceCount == 0) {
    M5.Lcd.setTextColor(RED, BLACK);
    M5.Lcd.setCursor(5, 40);
    M5.Lcd.print("No devices       ");
    M5.Lcd.setTextColor(TFT_DARKGREY, BLACK);
    M5.Lcd.setCursor(5, 65);
    M5.Lcd.print("Hold B: rescan   ");
    return;
  }

  // Show up to 4 devices at size 2
  int maxVisible = 4;
  int lineHeight = 22;
  int startY = 24;

  for (int i = scrollOffset; i < min(scrollOffset + maxVisible, deviceCount);
       i++) {
    BluetoothDevice dev = pairingMgr->getDevice(i);
    int y = startY + (i - scrollOffset) * lineHeight;

    M5.Lcd.setTextSize(2);
    M5.Lcd.setCursor(5, y);

    if (i == selected) {
      M5.Lcd.setTextColor(GREEN, BLACK);
      M5.Lcd.print(">");
    } else {
      M5.Lcd.setTextColor(TFT_DARKGREY, BLACK);
      M5.Lcd.print(" ");
    }

    // Device name (truncate to fit, pad to clear)
    M5.Lcd.setTextColor(i == selected ? WHITE : TFT_LIGHTGREY, BLACK);
    String name = dev.name;
    if (name.length() > 17) {
      name = name.substring(0, 14) + "..";
    }
    // Pad name to 17 chars to overwrite old text
    while (name.length() < 17)
      name += " ";
    M5.Lcd.print(name);
  }

  // Clear remaining lines if fewer devices than maxVisible
  for (int i = deviceCount - scrollOffset; i < maxVisible; i++) {
    int y = startY + i * lineHeight;
    clearLine(y, lineHeight);
  }

  // Scroll indicators
  if (scrollOffset > 0) {
    M5.Lcd.setTextColor(TFT_CYAN, BLACK);
    M5.Lcd.setCursor(M5.Lcd.width() - 14, startY);
    M5.Lcd.print("^");
  }
  if (scrollOffset + maxVisible < deviceCount) {
    M5.Lcd.setTextColor(TFT_CYAN, BLACK);
    M5.Lcd.setCursor(M5.Lcd.width() - 14,
                     startY + (maxVisible - 1) * lineHeight);
    M5.Lcd.print("v");
  }

  // Footer
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor(5, M5.Lcd.height() - 18);
  M5.Lcd.setTextColor(TFT_DARKGREY, BLACK);
  M5.Lcd.print("A:Next B:Sel     ");
}

void Display::showPinEntry(const char *deviceName, int pinDigits[4],
                           int currentDigit) {
  switchScreen(SCREEN_PIN_ENTRY);

  // Header
  drawCenteredText("Enter PIN  ", 2, TFT_CYAN, 2);

  // Device name
  String devName = String(deviceName);
  if (devName.length() > 18) {
    devName = devName.substring(0, 15) + "..";
  }
  while (devName.length() < 18)
    devName += " ";
  drawCenteredText(devName.c_str(), 24, WHITE, 2);

  // PIN digits (large)
  M5.Lcd.setTextSize(4);
  int digitWidth = 28;
  int gap = 10;
  int totalWidth = 4 * digitWidth + 3 * gap;
  int startX = (M5.Lcd.width() - totalWidth) / 2;
  int y = 52;

  for (int i = 0; i < 4; i++) {
    int x = startX + i * (digitWidth + gap);

    if (i == currentDigit) {
      M5.Lcd.fillRect(x - 4, y - 4, digitWidth + 8, 36, TFT_DARKGREEN);
      M5.Lcd.setTextColor(WHITE, TFT_DARKGREEN);
    } else {
      M5.Lcd.setTextColor(TFT_LIGHTGREY, BLACK);
    }
    M5.Lcd.setCursor(x, y);
    M5.Lcd.print(pinDigits[i]);
  }

  // Caret indicator under current digit
  M5.Lcd.setTextSize(2);
  int caretX = startX + currentDigit * (digitWidth + gap) + digitWidth / 2 - 6;
  M5.Lcd.setTextColor(GREEN, BLACK);
  M5.Lcd.setCursor(caretX, y + 38);
  M5.Lcd.print("^^");

  // Footer
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor(5, M5.Lcd.height() - 18);
  M5.Lcd.setTextColor(TFT_DARKGREY, BLACK);
  M5.Lcd.print("A:+1 B:Next HB:OK");
}

void Display::showPairingStatus(const char *message, bool success) {
  switchScreen(SCREEN_PAIRING_STATUS);
  uint16_t color = success ? GREEN : RED;
  drawCenteredText(message, 50, color, 3);
}

// ========== Helpers ==========

void Display::drawCenteredText(const char *text, int y, uint16_t color) {
  drawCenteredText(text, y, color, 2);
}

void Display::drawCenteredText(const char *text, int y, uint16_t color,
                               int textSize) {
  M5.Lcd.setTextSize(textSize);
  M5.Lcd.setTextColor(color, BLACK);

  int charWidth = 6 * textSize;
  int textWidth = strlen(text) * charWidth;
  int x = (M5.Lcd.width() - textWidth) / 2;
  if (x < 0)
    x = 0;

  M5.Lcd.setCursor(x, y);
  M5.Lcd.print(text);
}
