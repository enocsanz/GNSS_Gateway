#include "NTRIPCaster.h"

NTRIPCaster::NTRIPCaster(uint16_t port) : port(port), bytesSent(0) {
  server = new WiFiServer(port);
}

NTRIPCaster::~NTRIPCaster() {
  stop();
  if (server) {
    delete server;
  }
}

bool NTRIPCaster::begin() {
  server->begin();
  server->setNoDelay(true);
  Serial.printf("[NTRIP] Caster started on port %d\n", port);
  Serial.printf("[NTRIP] Mount point: /%s\n", NTRIP_MOUNT_POINT);
  return true;
}

void NTRIPCaster::stop() {
  for (int i = 0; i < NTRIP_MAX_CLIENTS; i++) {
    if (streamClients[i]) {
      streamClients[i].stop();
    }
  }
  if (server) {
    server->stop();
  }
}

void NTRIPCaster::handleClients() {
  acceptNewClients();
  removeDisconnectedClients();
}

void NTRIPCaster::setCredentials(const char *user, const char *pass) {
  authUser = user ? String(user) : "";
  authPass = pass ? String(pass) : "";
  if (authUser.length() > 0) {
    Serial.printf("[NTRIP] Authentication enabled (User: %s)\n",
                  authUser.c_str());
  } else {
    Serial.println("[NTRIP] Authentication disabled (Open Access)");
  }
}

void NTRIPCaster::setBasePosition(double lat, double lon) {
  baseLat = lat;
  baseLon = lon;
}

void NTRIPCaster::acceptNewClients() {
  if (!server->hasClient())
    return;

  WiFiClient newClient = server->available();
  if (!newClient)
    return;

  // Read the HTTP request (with timeout)
  unsigned long start = millis();
  String request = "";
  while (millis() - start < 2000) {
    if (newClient.available()) {
      char c = newClient.read();
      request += c;
      if (request.endsWith("\r\n\r\n") || request.endsWith("\n\n"))
        break;
    }
    delay(1);
  }

  if (request.length() == 0) {
    newClient.stop();
    return;
  }

  // Handle Source Table request (usually doesn't require auth in v1, but we
  // check if configured)
  if (request.startsWith("GET / ") || request.startsWith("GET / HTTP")) {
    sendSourceTable(newClient);
    newClient.stop();
    return;
  }

  // Check for mount point request
  String mountPath = String("/") + NTRIP_MOUNT_POINT;
  if (request.startsWith("GET " + mountPath + " ") ||
      request.startsWith("GET " + mountPath + " HTTP")) {

    // VALIDATE AUTHENTICATION
    if (!isAuthorized(request)) {
      Serial.println("[NTRIP] ✗ Unauthorized access attempt!");
      sendUnauthorized(newClient);
      newClient.stop();
      return;
    }

    // Data stream request
    Serial.println("[NTRIP] Stream request for mount: " +
                   String(NTRIP_MOUNT_POINT));

    bool added = false;
    for (int i = 0; i < NTRIP_MAX_CLIENTS; i++) {
      if (!streamClients[i] || !streamClients[i].connected()) {
        sendICYResponse(newClient);
        streamClients[i] = newClient;
        added = true;
        Serial.printf("[NTRIP] ✓ Client connected (slot %d): %s\n", i,
                      newClient.remoteIP().toString().c_str());
        break;
      }
    }

    if (!added) {
      newClient.print("HTTP/1.1 503 Service Unavailable\r\n\r\n");
      newClient.stop();
    }
    return;
  }

  sendSourceTable(newClient);
  newClient.stop();
}

bool NTRIPCaster::isAuthorized(const String &request) {
  if (authUser.length() == 0)
    return true; // Open access

  int authIdx = request.indexOf("Authorization: Basic ");
  if (authIdx == -1)
    return false;

  int endIdx = request.indexOf("\r\n", authIdx);
  String encoded = request.substring(authIdx + 21, endIdx);
  encoded.trim();

  // Decode Base64 (Basic decoding for user:pass)
  String decoded = "";
  static const char *b64 =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int val = 0, valb = -8;
  for (char c : encoded) {
    if (c == '=')
      break;
    const char *p = strchr(b64, c);
    if (p) {
      val = (val << 6) + (p - b64);
      valb += 6;
      if (valb >= 0) {
        decoded += (char)((val >> valb) & 0xFF);
        valb -= 8;
      }
    }
  }

  String expected = authUser + ":" + authPass;
  return (decoded == expected);
}

void NTRIPCaster::sendUnauthorized(WiFiClient &client) {
  client.print("HTTP/1.1 401 Unauthorized\r\n");
  client.print("WWW-Authenticate: Basic realm=\"GNSS Gateway\"\r\n");
  client.print("Content-Type: text/plain\r\n");
  client.print("Connection: close\r\n");
  client.print("\r\n");
  client.print("401 Unauthorized - NTRIP Caster requiring credentials\r\n");
  client.flush();
}

void NTRIPCaster::removeDisconnectedClients() {
  for (int i = 0; i < NTRIP_MAX_CLIENTS; i++) {
    if (streamClients[i] && !streamClients[i].connected()) {
      Serial.printf("[NTRIP] Client disconnected (slot %d)\n", i);
      streamClients[i].stop();
    }
  }
}

void NTRIPCaster::sendSourceTable(WiFiClient &client) {
  String table = "SOURCETABLE 200 OK\r\n";
  table += "Content-Type: text/plain\r\n";
  table += "Server: GNSS_Gateway/3.0\r\n\r\n";

  table += "STR;";
  table += NTRIP_MOUNT_POINT;
  table += ";GNSS Gateway;RTCM "
           "3.x;;2;GPS+GLO+GAL+BDS;NONE;ESP;";
  table += String(baseLat, 4) + ";" + String(baseLon, 4) + ";";
  table += "0;0;GNSS Gateway;none;";
  table += (authUser.length() > 0 ? "B" : "N"); // B = Basic, N = None
  table += ";N;0;;\r\n";
  table += "ENDSOURCETABLE\r\n";

  client.print(table);
}

void NTRIPCaster::sendICYResponse(WiFiClient &client) {
  client.print("ICY 200 OK\r\n");
  client.print("Content-Type: gnss/data\r\n");
  client.print("Server: GNSS_Gateway/3.0\r\n\r\n");
  client.flush();
}

void NTRIPCaster::broadcast(const uint8_t *data, size_t length) {
  if (length == 0)
    return;
  for (int i = 0; i < NTRIP_MAX_CLIENTS; i++) {
    if (streamClients[i] && streamClients[i].connected()) {
      streamClients[i].write(data, length);
    }
  }
}

int NTRIPCaster::getClientCount() {
  int count = 0;
  for (int i = 0; i < NTRIP_MAX_CLIENTS; i++) {
    if (streamClients[i] && streamClients[i].connected())
      count++;
  }
  return count;
}

uint32_t NTRIPCaster::getBytesSent() { return bytesSent; }
