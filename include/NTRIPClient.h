#ifndef NTRIP_CLIENT_H
#define NTRIP_CLIENT_H

#include <Arduino.h>
#include <WiFi.h>

class NTRIPClient {
public:
  NTRIPClient();
  ~NTRIPClient();

  bool begin(const char *host, uint16_t port, const char *mount,
             const char *user, const char *pass);
  void stop();
  void update();

  // Check if new data is available
  int available();
  // Read received RTCM data
  int read(uint8_t *buffer, size_t size);

  bool isConnected();
  uint32_t getBufferFullCount() { return _bufferFullCount; }

private:
  WiFiClient _client;
  String _host;
  uint16_t _port;
  String _mount;
  String _user;
  String _pass;

  bool _connected;
  unsigned long _lastReconnectAttempt;
  uint32_t _bufferFullCount;

  String base64Encode(String str);
  bool connectToCaster();
};

#endif // NTRIP_CLIENT_H
