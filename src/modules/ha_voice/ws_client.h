#pragma once
#ifdef ARDUINO
#include <Arduino.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>

/*
 * Minimal RFC-6455 WebSocket client backed by WiFiClient / WiFiClientSecure.
 *
 * Only implements what the HA WebSocket API needs:
 *   - Text frame send/receive
 *   - Binary frame send/receive
 *   - Continuation and ping/pong handled transparently
 *
 * Usage:
 *   WsClient ws;
 *   if (!ws.connect("192.168.1.100", 8123, "/api/websocket")) ...
 *   ws.sendText("{\"type\":\"auth\", ...}");
 *   WsFrame f = ws.read(2000);
 *   ws.close();
 */

struct WsFrame {
    bool   ok      = false;
    bool   isBinary = false;
    bool   isClosed = false;
    String text;             // valid when !isBinary && ok
    std::vector<uint8_t> data; // valid when isBinary && ok
};

class WsClient {
public:
    WsClient() : _ssl(false) {}
    ~WsClient() { close(); }

    // connect to ws:// or wss://  (ssl=true for wss://)
    bool connect(const String &host, uint16_t port, const String &path, bool ssl = false);

    bool sendText(const String &text);
    bool sendBinary(const uint8_t *data, size_t len);

    // Read one frame, timeout in ms (0 = non-blocking poll)
    WsFrame read(uint32_t timeoutMs = 3000);

    bool isConnected() const;
    void close();

private:
    WiFiClient       _client;
    WiFiClientSecure _sslClient;
    bool             _ssl;
    bool             _connected = false;

    Stream *stream();
    bool sendFrame(uint8_t opcode, const uint8_t *data, size_t len);
    bool readExact(uint8_t *buf, size_t len, uint32_t timeoutMs);
};

#endif // ARDUINO
