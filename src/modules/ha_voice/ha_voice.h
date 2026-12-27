#pragma once
#ifdef ARDUINO
#include <Arduino.h>

/*
 * Home Assistant voice assistant for M5StickC Plus2.
 *
 * Connects to the HA WebSocket API, runs the Assist Pipeline in STT→intent
 * mode, streams 16-kHz 16-bit mono PCM from the PDM microphone, and shows
 * recognised speech and the assistant's reply on the display.
 *
 * Config stored in LittleFS at /ha_voice.json:
 *   { "url": "ws://192.168.1.100:8123/api/websocket", "token": "eyJ..." }
 *
 * The web UI also exposes a /ha_voice endpoint for editing these settings.
 */

void ha_voice_run();

// Called from the web interface to serve the config page
void ha_voice_web_config(void *req);

#endif // ARDUINO
