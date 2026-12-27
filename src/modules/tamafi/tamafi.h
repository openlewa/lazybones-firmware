#pragma once
#ifdef ARDUINO

/*
 * TamaFi – Virtual pet for M5StickC Plus2
 *
 * C++ port of the original MicroPython TamaFi by the repo owner.
 *
 * Features preserved:
 *   - Pet stats (hunger, happiness, energy, health, stress)
 *   - Mood system + animation
 *   - Evolution: Egg → Baby → Child → Teen → Adult
 *   - Zone system driven by real WiFi congestion scan
 *   - BLE neighbourhood count from passive advertisement scan
 *   - Stress from battery level and IMU shake
 *   - Care actions: feed, play, sleep, medicine, pet
 *   - Mini-game (reaction game)
 *   - Item collection from crowded zones
 *   - Persistence in LittleFS JSON
 *   - RGB LED status (via led_control if available)
 *   - 3-button UI: UP=cycle, SEL=confirm, ESC=back
 */

void tamafi_run();

#endif // ARDUINO
