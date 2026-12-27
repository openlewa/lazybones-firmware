#ifdef ARDUINO
#include "ha_voice.h"
#include "ws_client.h"
#include "core/display.h"
#include "core/mykeyboard.h"
#include "core/settings.h"
#include "core/wifi/wifi_common.h"
#include "modules/others/audio.h"
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <globals.h>

// I2S PDM mic – we reuse the existing mic module's capture API
#include "modules/others/mic.h"

#define HA_SAMPLE_RATE  16000
#define HA_FRAME_MS     200          // ms per audio chunk sent to HA
#define HA_FRAME_SAMPLES (HA_SAMPLE_RATE * HA_FRAME_MS / 1000)  // 3200 samples
#define HA_FRAME_BYTES  (HA_FRAME_SAMPLES * 2)                   // 16-bit mono = 6400 bytes

static const char *CFG_PATH = "/ha_voice.json";

// -----------------------------------------------------------------------
// Config helpers
// -----------------------------------------------------------------------

struct HaConfig {
    String url;    // e.g. "ws://192.168.1.100:8123/api/websocket"
    String token;  // long-lived access token
};

static bool load_config(HaConfig &cfg) {
    File f = LittleFS.open(CFG_PATH, "r");
    if (!f) return false;
    JsonDocument doc;
    if (deserializeJson(doc, f) != DeserializationError::Ok) { f.close(); return false; }
    f.close();
    cfg.url   = doc["url"].as<String>();
    cfg.token = doc["token"].as<String>();
    return cfg.url.length() > 0 && cfg.token.length() > 0;
}

static void save_config(const HaConfig &cfg) {
    JsonDocument doc;
    doc["url"]   = cfg.url;
    doc["token"] = cfg.token;
    File f = LittleFS.open(CFG_PATH, "w");
    if (!f) return;
    serializeJson(doc, f);
    f.close();
}

// -----------------------------------------------------------------------
// URL parser: extract host, port, path, ssl
// -----------------------------------------------------------------------

static bool parse_ws_url(const String &url, String &host, uint16_t &port,
                          String &path, bool &ssl) {
    // Formats: ws://host:port/path  or  wss://host:port/path
    if (url.startsWith("wss://")) {
        ssl  = true;
        int rest = 6;
        int slash = url.indexOf('/', rest);
        String hostPort = slash < 0 ? url.substring(rest) : url.substring(rest, slash);
        path = slash < 0 ? String("/") : url.substring(slash);
        int colon = hostPort.indexOf(':');
        if (colon < 0) { host = hostPort; port = 443; }
        else { host = hostPort.substring(0, colon); port = hostPort.substring(colon + 1).toInt(); }
        return true;
    } else if (url.startsWith("ws://")) {
        ssl  = false;
        int rest = 5;
        int slash = url.indexOf('/', rest);
        String hostPort = slash < 0 ? url.substring(rest) : url.substring(rest, slash);
        path = slash < 0 ? String("/") : url.substring(slash);
        int colon = hostPort.indexOf(':');
        if (colon < 0) { host = hostPort; port = 8123; }
        else { host = hostPort.substring(0, colon); port = hostPort.substring(colon + 1).toInt(); }
        return true;
    }
    return false;
}

// -----------------------------------------------------------------------
// I2S / PDM mic open/close for HA use
// -----------------------------------------------------------------------

// Thin wrappers that use the shared mic_capture_samples() from mic.h so we
// avoid opening a second I2S channel while the firmware mic module's static
// channel might still be alive.
static bool mic_read_frame(int16_t *out_buf, size_t count) {
    int16_t *samples = nullptr;
    uint32_t actualRate = 0;
    bool ok = mic_capture_samples((uint32_t)count, HA_SAMPLE_RATE, 1.5f, &samples, &actualRate);
    if (ok && samples) {
        memcpy(out_buf, samples, count * sizeof(int16_t));
        free(samples);
        return true;
    }
    if (samples) free(samples);
    return false;
}

// -----------------------------------------------------------------------
// Display helpers
// -----------------------------------------------------------------------

static void show_status(const String &line1, const String &line2 = "",
                         const String &line3 = "", uint16_t col = 0) {
    if (!col) col = bruceConfig.priColor;
    tft.fillScreen(bruceConfig.bgColor);
    tft.setTextSize(1);
    tft.setTextColor(col, bruceConfig.bgColor);
    tft.drawString("HA Voice", 2, 2);
    tft.drawLine(0, 13, tftWidth, 13, bruceConfig.priColor);

    // Scrollable display for long text
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    // Split lines at word boundaries to fit tftWidth chars
    auto drawWrapped = [&](const String &text, int &y) {
        String remaining = text;
        while (remaining.length() > 0 && y < tftHeight - 10) {
            int maxChars = tftWidth / 6;
            String chunk = remaining.substring(0, maxChars);
            remaining = remaining.substring(chunk.length());
            tft.drawString(chunk, 2, y);
            y += 11;
        }
    };

    int y = 18;
    if (line1.length() > 0) {
        tft.setTextColor(TFT_CYAN, bruceConfig.bgColor);
        drawWrapped(line1, y);
    }
    if (line2.length() > 0) {
        tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
        drawWrapped(line2, y);
    }
    if (line3.length() > 0) {
        tft.setTextColor(TFT_YELLOW, bruceConfig.bgColor);
        drawWrapped(line3, y);
    }
}

static void show_listening(bool listening) {
    int x = tftWidth - 50, y = tftHeight - 12;
    tft.fillRect(x, y, 50, 12, bruceConfig.bgColor);
    if (listening) {
        tft.setTextColor(TFT_RED, bruceConfig.bgColor);
        tft.drawString("REC", x, y);
    } else {
        tft.setTextColor(TFT_DARKGREY, bruceConfig.bgColor);
        tft.drawString("[SEL]=talk", tftWidth / 2 - 28, y);
    }
}

// -----------------------------------------------------------------------
// Config UI
// -----------------------------------------------------------------------

static void config_menu(HaConfig &cfg) {
    int sel = 0;
    while (!returnToMenu) {
        tft.fillScreen(bruceConfig.bgColor);
        tft.setTextSize(1);
        tft.setTextColor(TFT_YELLOW, bruceConfig.bgColor);
        tft.drawString("HA Voice Config", 2, 2);
        tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
        const char *items[] = { "Edit URL", "Edit Token", "Save & Back" };
        for (int i = 0; i < 3; i++) {
            uint16_t c = (i == sel) ? TFT_GREEN : bruceConfig.priColor;
            tft.setTextColor(c, bruceConfig.bgColor);
            char buf[32]; snprintf(buf, sizeof(buf), "%s %s", (i == sel ? ">" : " "), items[i]);
            tft.drawString(buf, 5, 25 + i * 15);
        }
        // Show current values (truncated)
        tft.setTextColor(TFT_DARKGREY, bruceConfig.bgColor);
        tft.drawString(cfg.url.substring(0, 30), 5, 80);
        String tok = cfg.token.length() > 8 ? cfg.token.substring(0, 6) + "..." : cfg.token;
        tft.drawString("tok:" + tok, 5, 92);

        delay(100);
        checkReboot();

        bool prevP = PrevPress; if (prevP) { PrevPress = false; }
        bool dnP   = NextPress; if (dnP)   { NextPress = false; }
        bool selP  = SelPress;  if (selP)  { SelPress = false; }
        bool escP  = EscPress;  if (escP)  { EscPress = false; }

        if (escP) break;
        if (prevP) sel = (sel + 2) % 3;
        if (dnP)   sel = (sel + 1) % 3;
        if (selP) {
            if (sel == 0) cfg.url   = keyboard(cfg.url,   200, "HA WS URL (ws://host:8123/api/websocket):");
            if (sel == 1) cfg.token = keyboard(cfg.token, 400, "Long-lived Access Token:", true);
            if (sel == 2) { save_config(cfg); break; }
        }
    }
}

// -----------------------------------------------------------------------
// Main pipeline run
// -----------------------------------------------------------------------

void ha_voice_run() {
    // Ensure WiFi is connected
    if (!WiFi.isConnected()) {
        show_status("No WiFi", "Connect first via", "WiFi menu");
        delay(2000);
        return;
    }

    HaConfig cfg;
    if (!load_config(cfg)) {
        // First run: prompt for config
        cfg.url   = "ws://192.168.1.100:8123/api/websocket";
        cfg.token = "";
        show_status("First-time setup", "Configure HA URL", "and token");
        delay(1500);
        config_menu(cfg);
        if (cfg.token.length() == 0) return;
    }

    // Main UI loop
    String stt_text   = "";
    String reply_text = "";
    bool configuring  = false;

    while (!returnToMenu) {
        show_status(
            stt_text.length()   ? "You: "   + stt_text   : "Ready",
            reply_text.length() ? "HA: "    + reply_text : "",
            ""
        );
        show_listening(false);

        tft.setTextColor(TFT_DARKGREY, bruceConfig.bgColor);
        tft.drawString("[SEL]=speak [UP/M5-B]=cfg", 2, tftHeight - 22);

        delay(80);
        checkReboot();

        bool prevP = PrevPress; if (prevP) { PrevPress = false; }
        bool selP  = SelPress;  if (selP)  { SelPress = false; }
        bool escP  = EscPress;  if (escP)  { EscPress = false; }

        if (escP) break;

        if (prevP) {
            config_menu(cfg);
            if (!load_config(cfg)) save_config(cfg);
            continue;
        }

        if (!selP) continue;

        // ---- Push-to-talk ----
        show_status("Connecting to HA...", cfg.url.substring(0, 30));

        String host; uint16_t port; String path; bool ssl;
        if (!parse_ws_url(cfg.url, host, port, path, ssl)) {
            show_status("Bad URL", cfg.url, "Edit in config");
            delay(2000); continue;
        }

        WsClient ws;
        if (!ws.connect(host, port, path, ssl)) {
            show_status("Connection failed", host + ":" + port);
            delay(2000); continue;
        }

        // ---- HA WebSocket auth handshake ----
        // 1. Wait for auth_required
        bool auth_ok = false;
        {
            WsFrame f = ws.read(5000);
            if (!f.ok) { show_status("No auth_required"); delay(2000); ws.close(); continue; }
            JsonDocument doc;
            if (deserializeJson(doc, f.text) != DeserializationError::Ok ||
                doc["type"].as<String>() != "auth_required") {
                show_status("Auth handshake err"); delay(2000); ws.close(); continue;
            }
        }
        // 2. Send auth
        {
            JsonDocument doc;
            doc["type"] = "auth";
            doc["access_token"] = cfg.token;
            String msg; serializeJson(doc, msg);
            ws.sendText(msg);
        }
        // 3. Wait for auth_ok / auth_invalid
        {
            WsFrame f = ws.read(5000);
            if (!f.ok) { show_status("Auth timeout"); delay(2000); ws.close(); continue; }
            JsonDocument doc;
            deserializeJson(doc, f.text);
            String t = doc["type"].as<String>();
            if (t == "auth_ok") { auth_ok = true; }
            else {
                show_status("Auth invalid", "Check token in config");
                delay(2500); ws.close(); continue;
            }
        }

        if (!auth_ok) { ws.close(); continue; }

        // ---- Start assist pipeline ----
        int msg_id = 1;
        uint8_t stt_handler_id = 0;

        {
            JsonDocument doc;
            doc["type"]        = "assist_pipeline/run";
            doc["id"]          = msg_id;
            doc["start_stage"] = "stt";
            doc["end_stage"]   = "intent";
            JsonObject inp = doc["input"].to<JsonObject>();
            inp["sample_rate"] = HA_SAMPLE_RATE;
            String msg; serializeJson(doc, msg);
            ws.sendText(msg);
        }

        // Wait for result with stt_binary_handler_id
        {
            WsFrame f = ws.read(5000);
            if (!f.ok) { show_status("Pipeline start failed"); delay(2000); ws.close(); continue; }
            JsonDocument doc;
            deserializeJson(doc, f.text);
            if (!doc["success"].as<bool>()) {
                String err = doc["error"]["message"].as<String>();
                show_status("Pipeline error", err);
                delay(2500); ws.close(); continue;
            }
            stt_handler_id = (uint8_t)doc["result"]["runner_data"]["stt_binary_handler_id"].as<int>();
        }

        show_status("Listening...", "Press SEL to stop", "(max 8s)");
        show_listening(true);

        // Stream audio until another SEL press or timeout
        static int16_t pcm_buf[HA_FRAME_SAMPLES];
        static uint8_t ws_buf[HA_FRAME_BYTES + 1]; // +1 for handler_id prefix

        uint32_t record_start = millis();
        const uint32_t MAX_RECORD_MS = 8000; // 8 s max
        bool stop_requested = false;

        // Clear any pending button state
        SelPress = false;
        delay(300);

        while (millis() - record_start < MAX_RECORD_MS && !returnToMenu && !stop_requested) {
            // Read a PCM frame
            if (!mic_read_frame(pcm_buf, HA_FRAME_SAMPLES)) break;

            // Build binary WebSocket payload: [handler_id] [pcm_data...]
            ws_buf[0] = stt_handler_id;
            memcpy(ws_buf + 1, pcm_buf, HA_FRAME_BYTES);
            ws.sendBinary(ws_buf, HA_FRAME_BYTES + 1);

            // Check for HA events (non-blocking)
            WsFrame evt = ws.read(0);
            if (evt.ok && !evt.isBinary) {
                JsonDocument doc;
                if (deserializeJson(doc, evt.text) == DeserializationError::Ok) {
                    String etype = doc["event"]["type"].as<String>();
                    if (etype == "stt-end") {
                        stt_text = doc["event"]["data"]["stt_output"]["text"].as<String>();
                        show_status("Heard:", stt_text);
                        show_listening(true);
                    }
                }
            }

            // Stop on SEL press, ESC press, or return-to-menu
            InputHandler();
            if (SelPress) { SelPress = false; stop_requested = true; }
            if (EscPress) { EscPress = false; stop_requested = true; }
        }

        // Send empty binary to signal end-of-audio
        ws_buf[0] = stt_handler_id;
        ws.sendBinary(ws_buf, 1);

        show_status("Processing...", stt_text);

        // Wait for final events
        uint32_t t0 = millis();
        while (millis() - t0 < 10000 && ws.isConnected() && !returnToMenu) {
            WsFrame f = ws.read(1000);
            if (f.isClosed) break;
            if (!f.ok || f.isBinary) continue;

            JsonDocument doc;
            if (deserializeJson(doc, f.text) != DeserializationError::Ok) continue;

            String etype = doc["event"]["type"].as<String>();

            if (etype == "stt-end" && stt_text.length() == 0)
                stt_text = doc["event"]["data"]["stt_output"]["text"].as<String>();

            if (etype == "intent-end") {
                // Extract speech response
                reply_text = doc["event"]["data"]["intent_output"]["response"]
                               ["speech"]["plain"]["speech"].as<String>();
                break;
            }
            if (etype == "error") {
                reply_text = "Error: " + doc["event"]["data"]["message"].as<String>();
                break;
            }
            if (etype == "run-end") break;
        }

        ws.close();

        show_status(
            stt_text.length()   ? "You: " + stt_text   : "No speech detected",
            reply_text.length() ? "HA: "  + reply_text : ""
        );

        // Brief tone feedback
        _tone(1000, 80);
    }
}

#endif // ARDUINO
