#include "NTRIPClient.h"

// Base64 lookup table
static const char base64_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                   "abcdefghijklmnopqrstuvwxyz"
                                   "0123456789+/";

NTRIPClient::NTRIPClient()
    : _connected(false), _lastReconnectAttempt(0), _bufferFullCount(0) {}

NTRIPClient::~NTRIPClient() { stop(); }

bool NTRIPClient::begin(const char *host, uint16_t port, const char *mount,
                        const char *user, const char *pass) {
  _host = host;
  _port = port;
  _mount = mount;
  _user = user;
  _pass = pass;

  return connectToCaster();
}

void NTRIPClient::stop() {
  if (_client.connected()) {
    _client.stop();
  }
  _connected = false;
}

void NTRIPClient::update() {
  if (!_connected || !_client.connected()) {
    if (millis() - _lastReconnectAttempt > 10000) {
      _lastReconnectAttempt = millis();
      connectToCaster();
    }
  }
}

int NTRIPClient::available() {
  if (!_connected || !_client.connected())
    return 0;
  return _client.available();
}

int NTRIPClient::read(uint8_t *buffer, size_t size) {
  if (!_connected || !_client.connected())
    return 0;
  return _client.read(buffer, size);
}

bool NTRIPClient::isConnected() { return _connected && _client.connected(); }

bool NTRIPClient::connectToCaster() {
  _connected = false;
  Serial.printf("[NTRIP] Connecting to %s:%d/%s...\n", _host.c_str(), _port,
                _mount.c_str());

  if (!_client.connect(_host.c_str(), _port)) {
    Serial.println("[NTRIP] Connection failed.");
    return false;
  }

  // Construct NTRIP request
  String request = "GET /" + _mount + " HTTP/1.0\r\n";
  request += "User-Agent: NTRIP ESP32 Client 3.0\r\n";

  if (_user.length() > 0) {
    String auth = _user + ":" + _pass;
    request += "Authorization: Basic " + base64Encode(auth) + "\r\n";
  }

  request += "Connection: close\r\n";
  request += "\r\n";

  _client.print(request);

  // Check respond
  unsigned long start = millis();
  String response = "";
  while (millis() - start < 5000) {
    if (_client.available()) {
      String line = _client.readStringUntil('\n');
      line.trim();
      if (line.startsWith("ICY 200 OK") || line.startsWith("HTTP/1.0 200 OK") ||
          line.startsWith("HTTP/1.1 200 OK")) {
        Serial.println("[NTRIP] ✓ Connected to caster!");
        _connected = true;
        // Read remaining headers
        while (_client.available()) {
          String h = _client.readStringUntil('\n');
          if (h == "\r" || h == "")
            break;
        }
        return true;
      } else if (line.length() > 0) {
        Serial.println("[NTRIP] ✗ Caster response: " + line);
        break;
      }
    }
    delay(10);
  }

  _client.stop();
  return false;
}

String NTRIPClient::base64Encode(String str) {
  String encoded = "";
  int i = 0;
  int j = 0;
  unsigned char char_array_3[3];
  unsigned char char_array_4[4];
  const char *bytes = str.c_str();
  int len = str.length();

  while (len--) {
    char_array_3[i++] = *(bytes++);
    if (i == 3) {
      char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
      char_array_4[1] =
          ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
      char_array_4[2] =
          ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);
      char_array_4[3] = char_array_3[2] & 0x3f;

      for (i = 0; (i < 4); i++)
        encoded += base64_chars[char_array_4[i]];
      i = 0;
    }
  }

  if (i) {
    for (j = i; j < 3; j++)
      char_array_3[j] = '\0';

    char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
    char_array_4[1] =
        ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
    char_array_4[2] =
        ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);
    char_array_4[3] = char_array_3[2] & 0x3f;

    for (j = 0; (j < i + 1); j++)
      encoded += base64_chars[char_array_4[j]];

    while ((i++ < 3))
      encoded += '=';
  }

  return encoded;
}
