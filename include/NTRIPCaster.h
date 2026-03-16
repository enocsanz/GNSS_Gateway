#ifndef NTRIP_CASTER_H
#define NTRIP_CASTER_H

#include "Config.h"
#include <Arduino.h>
#include <WiFi.h>

class NTRIPCaster {
public:
  NTRIPCaster(uint16_t port = NTRIP_PORT);
  ~NTRIPCaster();

  bool begin();
  void stop();
  void handleClients();
  void broadcast(const uint8_t *data, size_t length);

  void setCredentials(const char *user, const char *pass);
  void setBasePosition(double lat, double lon);
  int getClientCount();
  uint32_t getBytesSent();

private:
  WiFiServer *server;
  WiFiClient streamClients[NTRIP_MAX_CLIENTS];
  uint16_t port;
  uint32_t bytesSent;

  double baseLat;
  double baseLon;

  String authUser;
  String authPass;

  void acceptNewClients();
  void removeDisconnectedClients();
  void handleNTRIPRequest(WiFiClient &client);
  void sendSourceTable(WiFiClient &client);
  void sendICYResponse(WiFiClient &client);
  void sendUnauthorized(WiFiClient &client);
  bool isAuthorized(const String &request);
};

#endif // NTRIP_CASTER_H
