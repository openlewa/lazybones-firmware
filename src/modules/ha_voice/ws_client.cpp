#ifdef ARDUINO
#include "ws_client.h"
#include <mbedtls/base64.h>
#include <esp_random.h>

Stream *WsClient::stream() {
    if (_ssl) return &_sslClient;
    return &_client;
}

static String base64Encode(const uint8_t *in, size_t len) {
    size_t outLen = 0;
    // mbedtls needs floor((len+2)/3)*4 + 1 bytes
    size_t bufLen = ((len + 2) / 3) * 4 + 1;
    std::vector<unsigned char> buf(bufLen);
    mbedtls_base64_encode(buf.data(), bufLen, &outLen, in, len);
    buf[outLen] = '\0';
    return String((char *)buf.data());
}

bool WsClient::connect(const String &host, uint16_t port, const String &path, bool ssl) {
    _ssl = ssl;
    _connected = false;

    if (ssl) {
        _sslClient.setInsecure(); // accept any cert (HA is usually on local network)
        if (!_sslClient.connect(host.c_str(), port)) return false;
    } else {
        if (!_client.connect(host.c_str(), port)) return false;
    }

    // Generate Sec-WebSocket-Key (16 random bytes, base64)
    uint8_t key[16];
    esp_fill_random(key, sizeof(key));
    String keyB64 = base64Encode(key, sizeof(key));

    // Send HTTP Upgrade
    Stream *s = stream();
    s->printf("GET %s HTTP/1.1\r\n", path.c_str());
    s->printf("Host: %s:%u\r\n", host.c_str(), port);
    s->print("Upgrade: websocket\r\n");
    s->print("Connection: Upgrade\r\n");
    s->printf("Sec-WebSocket-Key: %s\r\n", keyB64.c_str());
    s->print("Sec-WebSocket-Version: 13\r\n");
    s->print("\r\n");

    // Read response header
    String line;
    bool got101 = false;
    uint32_t t0 = millis();
    while (millis() - t0 < 5000) {
        if (ssl ? _sslClient.available() : _client.available()) {
            char c = ssl ? _sslClient.read() : _client.read();
            if (c == '\n') {
                line.trim();
                if (line.startsWith("HTTP/1.1 101")) got101 = true;
                if (line.length() == 0 && got101) { _connected = true; return true; }
                line = "";
            } else if (c != '\r') {
                line += c;
            }
        }
        delay(1);
    }
    return false;
}

bool WsClient::isConnected() const {
    if (!_connected) return false;
    if (_ssl) return _sslClient.connected();
    return _client.connected();
}

void WsClient::close() {
    if (_ssl) _sslClient.stop();
    else _client.stop();
    _connected = false;
}

bool WsClient::readExact(uint8_t *buf, size_t len, uint32_t timeoutMs) {
    Stream *s = stream();
    uint32_t t0 = millis();
    size_t got = 0;
    while (got < len) {
        if (millis() - t0 > timeoutMs) return false;
        if (s->available() > 0) {
            buf[got++] = s->read();
        } else {
            delay(1);
        }
    }
    return true;
}

bool WsClient::sendFrame(uint8_t opcode, const uint8_t *data, size_t len) {
    // Client frames MUST be masked
    uint8_t maskKey[4];
    esp_fill_random(maskKey, 4);

    Stream *s = stream();

    // Header byte 1: FIN + opcode
    s->write((uint8_t)(0x80 | (opcode & 0x0F)));

    // Payload length + MASK bit (0x80)
    if (len <= 125) {
        s->write((uint8_t)(0x80 | len));
    } else if (len <= 65535) {
        s->write((uint8_t)(0x80 | 126));
        s->write((uint8_t)(len >> 8));
        s->write((uint8_t)(len & 0xFF));
    } else {
        s->write((uint8_t)(0x80 | 127));
        for (int i = 7; i >= 0; i--) s->write((uint8_t)((len >> (8 * i)) & 0xFF));
    }

    // Mask key
    s->write(maskKey, 4);

    // Masked payload (write in chunks to avoid huge stack allocs)
    const size_t CHUNK = 256;
    uint8_t buf[CHUNK];
    for (size_t off = 0; off < len; off += CHUNK) {
        size_t n = (len - off < CHUNK) ? len - off : CHUNK;
        for (size_t i = 0; i < n; i++)
            buf[i] = data[off + i] ^ maskKey[(off + i) & 3];
        s->write(buf, n);
    }
    return true;
}

bool WsClient::sendText(const String &text) {
    if (!isConnected()) return false;
    return sendFrame(0x01, (const uint8_t *)text.c_str(), text.length());
}

bool WsClient::sendBinary(const uint8_t *data, size_t len) {
    if (!isConnected()) return false;
    return sendFrame(0x02, data, len);
}

WsFrame WsClient::read(uint32_t timeoutMs) {
    WsFrame frame;
    if (!isConnected()) { frame.isClosed = true; return frame; }

    Stream *s = stream();
    uint32_t t0 = millis();

    // Wait for data
    while (s->available() < 2) {
        if (millis() - t0 > timeoutMs) return frame; // timeout, ok=false
        delay(1);
    }

    uint8_t h[2];
    if (!readExact(h, 2, 500)) return frame;

    bool fin     = (h[0] & 0x80) != 0;
    uint8_t op   = (h[0] & 0x0F);
    bool masked  = (h[1] & 0x80) != 0;
    uint64_t len = (h[1] & 0x7F);

    if (len == 126) {
        uint8_t b[2]; if (!readExact(b, 2, 500)) return frame;
        len = ((uint64_t)b[0] << 8) | b[1];
    } else if (len == 127) {
        uint8_t b[8]; if (!readExact(b, 8, 500)) return frame;
        len = 0;
        for (int i = 0; i < 8; i++) len = (len << 8) | b[i];
    }

    uint8_t maskKey[4] = {};
    if (masked) { if (!readExact(maskKey, 4, 500)) return frame; }

    // Guard against huge frames (server frames won't be masked anyway for HA WS API)
    if (len > 32768) {
        // Drain and return error
        uint32_t remaining = (uint32_t)len;
        while (remaining > 0 && isConnected()) {
            uint8_t tmp[64];
            size_t chunk = remaining < 64 ? remaining : 64;
            readExact(tmp, chunk, 1000);
            remaining -= chunk;
        }
        return frame;
    }

    std::vector<uint8_t> payload((size_t)len);
    if (len > 0 && !readExact(payload.data(), (size_t)len, 2000)) return frame;
    if (masked) {
        for (size_t i = 0; i < (size_t)len; i++)
            payload[i] ^= maskKey[i & 3];
    }

    // Handle control frames
    if (op == 0x08) { frame.isClosed = true; return frame; } // close
    if (op == 0x09) {
        // Ping – send pong
        sendFrame(0x0A, payload.data(), payload.size());
        return frame; // ok=false, caller retries
    }
    if (op == 0x0A) return frame; // pong, ignore

    frame.ok = fin; // only return complete (FIN) frames for simplicity
    if (op == 0x01 || op == 0x00) {
        // Text
        frame.isBinary = false;
        frame.text = String((char *)payload.data(), payload.size());
    } else if (op == 0x02) {
        frame.isBinary = true;
        frame.data = std::move(payload);
    }
    return frame;
}

#endif // ARDUINO
