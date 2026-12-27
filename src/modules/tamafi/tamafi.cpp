#ifdef ARDUINO
#include "tamafi.h"
#include "core/display.h"
#include "core/mykeyboard.h"
#include "core/settings.h"
#include "hal/power/gauge.h"
#include "modules/others/audio.h"
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <NimBLEDevice.h>
#include <WiFi.h>
#include <globals.h>

// If the board has an IMU header exposed, use it; otherwise stub it out.
#if defined(ARDUINO_M5STICK_C_PLUS2)
// M5StickC Plus2: MPU6886 on internal I2C bus (Wire)
// Bruce firmware doesn't pull in M5Unified, so we access the sensor via the
// existing bus_HAL helpers if available, or via Wire directly.
#define TAMAFI_HAS_IMU 1
#include <Wire.h>
static const uint8_t MPU6886_ADDR = 0x68;
static bool _imu_ok = false;

static void imu_init() {
    Wire.begin(21, 22);  // sys_i2c pins for the StickC Plus2
    Wire.beginTransmission(MPU6886_ADDR);
    uint8_t err = Wire.endTransmission();
    _imu_ok = (err == 0);
    if (_imu_ok) {
        // Wake up MPU6886
        Wire.beginTransmission(MPU6886_ADDR);
        Wire.write(0x6B); // PWR_MGMT_1
        Wire.write(0x00); // Clear sleep
        Wire.endTransmission();
    }
}

static bool imu_read_accel(float &ax, float &ay, float &az) {
    if (!_imu_ok) { ax = ay = az = 0; return false; }
    Wire.beginTransmission(MPU6886_ADDR);
    Wire.write(0x3B); // ACCEL_XOUT_H
    Wire.endTransmission(false);
    Wire.requestFrom((uint8_t)MPU6886_ADDR, (uint8_t)6);
    if (Wire.available() < 6) { ax = ay = az = 0; return false; }
    int16_t raw_x = (Wire.read() << 8) | Wire.read();
    int16_t raw_y = (Wire.read() << 8) | Wire.read();
    int16_t raw_z = (Wire.read() << 8) | Wire.read();
    // 2g range -> 16384 LSB/g
    ax = raw_x / 16384.0f;
    ay = raw_y / 16384.0f;
    az = raw_z / 16384.0f;
    return true;
}
#else
#define TAMAFI_HAS_IMU 0
static void imu_init() {}
static bool imu_read_accel(float &ax, float &ay, float &az) { ax=ay=az=0; return false; }
#endif

// ----------------------------------------------------------------
// Pet state enums
// ----------------------------------------------------------------
enum PetState { ST_EGG=0, ST_BABY, ST_CHILD, ST_TEEN, ST_ADULT };
static const char* STATE_NAMES[] = { "Egg", "Baby", "Child", "Teen", "Adult" };

enum PetMood  { MOOD_HAPPY=0, MOOD_NEUTRAL, MOOD_SAD, MOOD_SICK, MOOD_EXCITED };

enum Zone     { ZONE_QUIET=0, ZONE_CITY, ZONE_CROWDED };
static const char* ZONE_NAMES[] = { "Quiet Zone", "Lively City", "Crowded Mkt" };

// ----------------------------------------------------------------
// Pet data
// ----------------------------------------------------------------
struct Pet {
    PetState state       = ST_EGG;
    float    age         = 0;        // minutes
    float    hunger      = 50;
    float    happiness   = 50;
    float    energy      = 100;
    float    health      = 100;
    float    stress      = 0;
    PetMood  mood        = MOOD_NEUTRAL;
    int      evo_points  = 0;
    int      ble_nearby  = 0;
    int      wifi_count  = 0;
    float    wifi_cong   = 0;        // 0-100
    Zone     zone        = ZONE_QUIET;
    float    zone_regen  = 1.0f;
    float    zone_event  = 0.0f;
    int      anim_frame  = 0;
    uint32_t last_anim   = 0;
    // Items found in crowded zone (up to 20)
    char     items[20][24];
    int      item_count  = 0;
};

// ----------------------------------------------------------------
// Persistent storage
// ----------------------------------------------------------------
static const char* SAVE_PATH = "/tamafi_save.json";

static void pet_load(Pet &p) {
    File f = LittleFS.open(SAVE_PATH, "r");
    if (!f) return;
    JsonDocument doc;
    if (deserializeJson(doc, f) != DeserializationError::Ok) { f.close(); return; }
    f.close();
    p.state      = (PetState)doc["state"].as<int>();
    p.age        = doc["age"].as<float>();
    p.hunger     = doc["hunger"].as<float>();
    p.happiness  = doc["happiness"].as<float>();
    p.energy     = doc["energy"].as<float>();
    p.health     = doc["health"].as<float>();
    p.stress     = doc["stress"].as<float>();
    p.evo_points = doc["evo_points"].as<int>();
    p.item_count = 0;
    if (doc["items"].is<JsonArray>()) {
        for (JsonVariant v : doc["items"].as<JsonArray>()) {
            if (p.item_count >= 20) break;
            strncpy(p.items[p.item_count++], v.as<const char*>(), 23);
            p.items[p.item_count - 1][23] = '\0';
        }
    }
}

static void pet_save(const Pet &p) {
    JsonDocument doc;
    doc["state"]     = (int)p.state;
    doc["age"]       = p.age;
    doc["hunger"]    = p.hunger;
    doc["happiness"] = p.happiness;
    doc["energy"]    = p.energy;
    doc["health"]    = p.health;
    doc["stress"]    = p.stress;
    doc["evo_points"]= p.evo_points;
    JsonArray arr = doc["items"].to<JsonArray>();
    for (int i = 0; i < p.item_count; i++) arr.add(p.items[i]);

    File f = LittleFS.open(SAVE_PATH, "w");
    if (!f) return;
    serializeJson(doc, f);
    f.close();
}

// ----------------------------------------------------------------
// Radio scans (passive, observational only)
// ----------------------------------------------------------------

// Passive BLE advertisement scan: count nearby advertisers in ~2 seconds.
// No connection is established. Device addresses are counted but NOT stored.
static int ble_scan_passive() {
    NimBLEScan *scan = NimBLEDevice::getScan();
    scan->setActiveScan(false);  // passive – listen only, no connection requests
    scan->setInterval(100);
    scan->setWindow(99);
    scan->clearResults();
    // getResults(duration_ms, continue_previous) – blocks for 2 s
    NimBLEScanResults results = scan->getResults(2000, false);
    int count = results.getCount();
    scan->clearResults();
    return count;
}

// Passive WiFi scan: count networks, compute congestion from channels.
// No connection is made. SSIDs/BSSIDs are not stored.
static int wifi_scan_passive(float &congestion) {
    bool was_connected = WiFi.isConnected();
    bool was_ap = WiFi.AP.started();
    bool need_sta = !(WiFi.getMode() & WIFI_MODE_STA);

    if (need_sta) WiFi.mode(WIFI_STA);  // need STA mode to scan

    int n = WiFi.scanNetworks(false, true);
    if (n < 0) n = 0;

    // Compute congestion: count networks per 2.4 GHz channel group, sum strong signals
    int ch_count[14] = {};
    int strong = 0;
    for (int i = 0; i < n; i++) {
        int ch = WiFi.channel(i);
        if (ch >= 1 && ch <= 13) ch_count[ch]++;
        if (WiFi.RSSI(i) > -60) strong++;
    }
    int crowded = 0;
    for (int c = 1; c <= 13; c++) if (ch_count[c] > 2) crowded++;
    float avg = (n > 0) ? (float)n / 13.0f : 0;
    congestion = fminf(100.0f, avg * 15.0f + crowded * 10.0f + strong * 5.0f);

    WiFi.scanDelete();

    // Restore previous state
    if (need_sta && !was_connected && !was_ap) WiFi.mode(WIFI_OFF);

    return n;
}

// ----------------------------------------------------------------
// Pet logic update (called every ~50 ms, dt in seconds)
// ----------------------------------------------------------------

static void pet_update(Pet &p, float dt, float battery_pct, bool shaking) {
    p.age += dt / 60.0f;

    p.hunger    = fmaxf(0, p.hunger    - dt * 0.10f);
    p.happiness = fmaxf(0, p.happiness - dt * 0.05f);
    p.energy    = fmaxf(0, p.energy    - dt * 0.08f);

    // Stress
    float target_stress = 0;
    if (battery_pct < 20) target_stress += 50;
    else if (battery_pct < 40) target_stress += 25;
    if (shaking) target_stress += 30;
    if (p.zone == ZONE_CROWDED) target_stress += 20;
    if (p.stress < target_stress) p.stress = fminf(100, p.stress + dt * 2);
    else                           p.stress = fmaxf(0,   p.stress - dt * 1);

    // Health
    float avg = (p.hunger + p.happiness + p.energy) / 3.0f;
    if (avg < 30 || p.stress > 70) p.health = fmaxf(0,   p.health - dt * 0.2f);
    else if (avg > 70 && p.stress < 30) p.health = fminf(100, p.health + dt * 0.1f * p.zone_regen);

    // Mood
    if      (p.health < 30)              p.mood = MOOD_SICK;
    else if (p.stress > 70)              p.mood = MOOD_SAD;
    else if (avg < 30)                   p.mood = MOOD_SAD;
    else if (avg > 80 || p.ble_nearby>3) p.mood = MOOD_EXCITED;
    else if (avg > 60 && p.stress < 30)  p.mood = MOOD_HAPPY;
    else                                  p.mood = MOOD_NEUTRAL;

    // Zone effects
    switch (p.zone) {
        case ZONE_QUIET:
            p.zone_regen = 1.5f;
            p.zone_event = 0.001f;
            p.stress = fmaxf(0, p.stress - dt * 0.5f);
            break;
        case ZONE_CITY:
            p.zone_regen = 1.0f;
            p.zone_event = 0.005f;
            if ((float)random(100000) / 100000.0f < p.zone_event)
                p.happiness = fminf(100, p.happiness + 5);
            break;
        case ZONE_CROWDED:
            p.zone_regen = 0.7f;
            p.zone_event = 0.003f;
            // Rare item find
            if ((float)random(1000000) / 1000000.0f < 0.001f && p.item_count < 20) {
                snprintf(p.items[p.item_count++], 24, "Item #%d", p.item_count + 1);
            }
            break;
    }

    // Evolution
    if      (p.state == ST_EGG   && p.age >=  1) p.state = ST_BABY;
    else if (p.state == ST_BABY  && p.age >=  5) p.state = ST_CHILD;
    else if (p.state == ST_CHILD && p.age >= 15) p.state = ST_TEEN;
    else if (p.state == ST_TEEN  && p.age >= 30) p.state = ST_ADULT;

    // Animation frame
    uint32_t now = millis();
    if (now - p.last_anim > 500) { p.anim_frame ^= 1; p.last_anim = now; }
}

// ----------------------------------------------------------------
// Drawing helpers
// ----------------------------------------------------------------

static uint16_t moodColor(PetMood m) {
    switch (m) {
        case MOOD_HAPPY:    return TFT_GREEN;
        case MOOD_SAD:      return TFT_BLUE;
        case MOOD_SICK:     return TFT_DARKGREY;
        case MOOD_EXCITED:  return TFT_YELLOW;
        default:            return TFT_WHITE;
    }
}

static void drawStatBar(int x, int y, int w, int h, float value, uint16_t color, const char *label) {
    tft.setTextSize(1);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.drawString(label, x, y - 9);
    tft.fillRect(x, y, w, h, 0x4208);
    int fw = (int)(w * value / 100.0f);
    if (fw > 0) tft.fillRect(x, y, fw, h, color);
    tft.drawRect(x, y, w, h, bruceConfig.priColor);
}

static void drawPet(int cx, int cy, const Pet &p) {
    int s = 18;
    uint16_t col = moodColor(p.mood);
    tft.fillRoundRect(cx - s, cy - s, s * 2, s * 2, 4, col);
    // Eyes
    int ey = cy - 4;
    if (p.anim_frame == 0) {
        tft.fillRect(cx - 7, ey, 4, 4, bruceConfig.bgColor);
        tft.fillRect(cx + 3, ey, 4, 4, bruceConfig.bgColor);
    } else {
        tft.drawLine(cx - 7, ey + 2, cx - 3, ey + 2, bruceConfig.bgColor);
        tft.drawLine(cx + 3, ey + 2, cx + 7, ey + 2, bruceConfig.bgColor);
    }
    // Mouth
    int my = cy + 8;
    switch (p.mood) {
        case MOOD_HAPPY:
        case MOOD_EXCITED:
            tft.drawLine(cx - 7, my,     cx,     my + 3, bruceConfig.bgColor);
            tft.drawLine(cx,     my + 3, cx + 7, my,     bruceConfig.bgColor);
            break;
        case MOOD_SAD:
        case MOOD_SICK:
            tft.drawLine(cx - 7, my + 3, cx,     my,     bruceConfig.bgColor);
            tft.drawLine(cx,     my,     cx + 7, my + 3, bruceConfig.bgColor);
            break;
        default:
            tft.drawLine(cx - 7, my, cx + 7, my, bruceConfig.bgColor);
            break;
    }
}

static void drawMain(const Pet &p, bool menu_open, int menu_idx,
                     const char *const *menu_opts, int menu_len, bool scanning) {
    tft.fillScreen(bruceConfig.bgColor);

    // Status bar
    tft.setTextSize(1);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.drawString(STATE_NAMES[p.state], 2, 2);
    char agebuf[16]; snprintf(agebuf, sizeof(agebuf), "%.0fm", p.age);
    tft.drawString(agebuf, tftWidth / 2 - 10, 2);

    // Pet sprite (centered in upper half)
    int petY = 70;
    drawPet(tftWidth / 2, petY, p);

    // Stat bars (right side, narrow)
    int bx = 2, by = 14, bw = tftWidth / 2 - 6, bh = 4, bsp = 10;
    drawStatBar(bx, by + 0 * bsp, bw, bh, p.hunger,    TFT_RED,     "Hngr");
    drawStatBar(bx, by + 1 * bsp, bw, bh, p.happiness, TFT_YELLOW,  "Hppy");
    drawStatBar(bx, by + 2 * bsp, bw, bh, p.energy,    TFT_GREEN,   "Engy");
    drawStatBar(bx, by + 3 * bsp, bw, bh, p.health,    TFT_BLUE,    "Hlth");
    drawStatBar(bx, by + 4 * bsp, bw, bh, p.stress,    0xFD20,      "Strs");

    // Zone indicator
    int zy = tftHeight - 32;
    uint16_t zc = (p.zone == ZONE_QUIET) ? TFT_GREEN : (p.zone == ZONE_CITY) ? TFT_CYAN : TFT_ORANGE;
    tft.setTextColor(zc, bruceConfig.bgColor);
    tft.drawString(ZONE_NAMES[p.zone], 2, zy);

    // BLE + WiFi counts
    char buf[32];
    snprintf(buf, sizeof(buf), "BLE:%d WiFi:%d", p.ble_nearby, p.wifi_count);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.drawString(buf, 2, zy + 10);

    if (scanning) {
        tft.setTextColor(TFT_CYAN, bruceConfig.bgColor);
        tft.drawString("Scanning...", 2, zy + 20);
    } else {
        tft.setTextColor(TFT_DARKGREY, bruceConfig.bgColor);
        tft.drawString("SEL=menu", 2, zy + 20);
    }

    if (!menu_open) return;

    // Menu overlay
    int mx = 20, my = 55, mw = tftWidth - 40, mh = menu_len * 11 + 10;
    tft.fillRect(mx, my, mw, mh, bruceConfig.bgColor);
    tft.drawRect(mx, my, mw, mh, bruceConfig.priColor);
    for (int i = 0; i < menu_len; i++) {
        uint16_t c = (i == menu_idx) ? TFT_GREEN : bruceConfig.priColor;
        tft.setTextColor(c, bruceConfig.bgColor);
        char line[32];
        snprintf(line, sizeof(line), "%s %s", (i == menu_idx) ? ">" : " ", menu_opts[i]);
        tft.drawString(line, mx + 4, my + 4 + i * 11);
    }
}

// ----------------------------------------------------------------
// Mini-game: tap the button at the right moment
// ----------------------------------------------------------------
static void run_minigame(Pet &p) {
    int score = 0;
    int attempts = 0;
    const int MAX_ATTEMPTS = 5;

    while (attempts < MAX_ATTEMPTS && !returnToMenu) {
        tft.fillScreen(bruceConfig.bgColor);
        tft.setTextSize(1);
        tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
        tft.drawString("Mini-Game!", 50, 40);
        char s[24]; snprintf(s, sizeof(s), "Score: %d/%d", score, MAX_ATTEMPTS);
        tft.drawString(s, 50, 55);

        // Countdown bar
        uint32_t t0 = millis();
        int window_ms = 1200 - score * 100; // gets harder
        if (window_ms < 400) window_ms = 400;

        bool hit = false;
        while ((int)(millis() - t0) < window_ms && !returnToMenu) {
            int progress = (millis() - t0) * tftWidth / window_ms;
            tft.fillRect(0, 80, progress, 10, TFT_GREEN);
            tft.fillRect(progress, 80, tftWidth - progress, 10, bruceConfig.bgColor);
            delay(20);
            checkReboot();
            if (SelPress) { SelPress = false; hit = true; break; }
            if (EscPress) { EscPress = false; return; }
        }

        if (hit) {
            score++;
            tft.setTextColor(TFT_GREEN, bruceConfig.bgColor);
            tft.drawString("HIT!", 100, 100);
            _tone(1200, 80);
        } else {
            tft.setTextColor(TFT_RED, bruceConfig.bgColor);
            tft.drawString("Miss!", 100, 100);
            _tone(400, 150);
        }
        attempts++;
        delay(400);
    }

    // Award happiness/stress relief
    p.happiness = fminf(100, p.happiness + score * 4.0f);
    p.stress    = fmaxf(0,   p.stress    - score * 2.0f);
    p.evo_points += score;
    _tone(1500, 300);
}

// ----------------------------------------------------------------
// Stats screen
// ----------------------------------------------------------------
static void show_stats(const Pet &p) {
    tft.fillScreen(bruceConfig.bgColor);
    tft.setTextSize(1);
    tft.setTextColor(TFT_YELLOW, bruceConfig.bgColor);
    tft.drawString("=== STATS ===", 30, 10);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    int y = 25;
    char buf[32];
#define STAT_LINE(label, val) \
    snprintf(buf, sizeof(buf), "%-8s %3d", label, (int)(val)); \
    tft.drawString(buf, 5, y); y += 11;

    STAT_LINE("Hunger:",   p.hunger);
    STAT_LINE("Happy:",    p.happiness);
    STAT_LINE("Energy:",   p.energy);
    STAT_LINE("Health:",   p.health);
    STAT_LINE("Stress:",   p.stress);
    STAT_LINE("Evo pts:", p.evo_points);
    STAT_LINE("Congst:",   p.wifi_cong);
    snprintf(buf, sizeof(buf), "Zone: %s", ZONE_NAMES[p.zone]);
    tft.drawString(buf, 5, y); y += 11;
    snprintf(buf, sizeof(buf), "Items: %d", p.item_count);
    tft.drawString(buf, 5, y);

    delay(100);
    while (!returnToMenu) {
        checkReboot();
        if (SelPress || EscPress) { SelPress = false; EscPress = false; break; }
        delay(50);
    }
}

// ----------------------------------------------------------------
// Items screen
// ----------------------------------------------------------------
static void show_items(const Pet &p) {
    tft.fillScreen(bruceConfig.bgColor);
    tft.setTextSize(1);
    tft.setTextColor(TFT_YELLOW, bruceConfig.bgColor);
    tft.drawString("=== ITEMS ===", 30, 5);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    if (p.item_count == 0) {
        tft.drawString("No items yet!", 10, 30);
        tft.drawString("Visit crowded", 10, 42);
        tft.drawString("zones to find", 10, 54);
        tft.drawString("rare items!", 10, 66);
    } else {
        for (int i = 0; i < p.item_count && i < 15; i++) {
            char buf[28]; snprintf(buf, sizeof(buf), "* %.22s", p.items[i]);
            tft.drawString(buf, 5, 25 + i * 11);
        }
    }
    delay(100);
    while (!returnToMenu) {
        checkReboot();
        if (SelPress || EscPress) { SelPress = false; EscPress = false; break; }
        delay(50);
    }
}

// ----------------------------------------------------------------
// Main game loop
// ----------------------------------------------------------------
void tamafi_run() {
    // Initialise NimBLE (safe to call multiple times; NimBLE is idempotent after first init)
    NimBLEDevice::init("");
    imu_init();

    Pet pet;
    pet_load(pet);

    static const char* MENU_OPTS[] = {
        "Feed", "Play", "Sleep", "Medicine",
        "BLE Scan", "WiFi Scan", "Stats", "Items", "Save & Exit"
    };
    const int MENU_LEN = 9;
    int menu_idx = 0;
    bool menu_open = false;

    uint32_t last_update = millis();
    uint32_t last_save   = millis();
    uint32_t last_ble    = 0;  // force scan soon
    uint32_t last_wifi   = 0;
    bool scanning = false;

    // Startup tone
    _tone(800, 80);
    delay(90);
    _tone(1000, 80);

    while (!returnToMenu) {
        uint32_t now = millis();
        float dt = (now - last_update) / 1000.0f;
        last_update = now;

        // --- Sensor reads ---
        float battery_pct = 100.0f;
#if defined(ANALOG_BAT_PIN)
        {
            int raw = analogRead(ANALOG_BAT_PIN);
            // Approximate: 3.3V ref, 2:1 divider, range 3.0-4.2V
            float v = (raw / 4095.0f) * 3.3f * 2.0f;
            battery_pct = fminf(100.0f, fmaxf(0.0f, (v - 3.0f) / 1.2f * 100.0f));
        }
#endif

        bool shaking = false;
#if TAMAFI_HAS_IMU
        {
            float ax, ay, az;
            if (imu_read_accel(ax, ay, az)) {
                float mag = sqrtf(ax * ax + ay * ay + az * az);
                shaking = (mag > 2.0f);  // threshold: 2g
            }
        }
#endif

        // --- Pet update ---
        pet_update(pet, dt, battery_pct, shaking);

        // --- Auto BLE scan every 60 s ---
        if (now - last_ble > 60000) {
            scanning = true;
            drawMain(pet, menu_open, menu_idx, MENU_OPTS, MENU_LEN, scanning);
            pet.ble_nearby = ble_scan_passive();
            pet.happiness = fminf(100, pet.happiness + pet.ble_nearby * 2.0f);
            last_ble = millis();
            scanning = false;
        }

        // --- Auto WiFi scan every 90 s ---
        if (now - last_wifi > 90000) {
            scanning = true;
            drawMain(pet, menu_open, menu_idx, MENU_OPTS, MENU_LEN, scanning);
            float cong;
            int n = wifi_scan_passive(cong);
            pet.wifi_count = n;
            pet.wifi_cong  = cong;
            pet.happiness  = fminf(100, pet.happiness + n * 1.0f);
            if      (cong < 30) pet.zone = ZONE_QUIET;
            else if (cong < 70) pet.zone = ZONE_CITY;
            else                 pet.zone = ZONE_CROWDED;
            last_wifi = millis();
            scanning = false;
        }

        // --- Auto save every 30 s ---
        if (now - last_save > 30000) {
            pet_save(pet);
            last_save = now;
        }

        // --- Draw ---
        drawMain(pet, menu_open, menu_idx, MENU_OPTS, MENU_LEN, scanning);

        // --- Input ---
        delay(50);
        checkReboot();

        bool prevP = PrevPress; if (prevP) PrevPress = false;
        bool downP = NextPress; if (downP) NextPress = false;
        bool selP  = SelPress;  if (selP)  SelPress  = false;
        bool escP  = EscPress;  if (escP)  EscPress  = false;

        if (menu_open) {
            if (prevP) menu_idx = (menu_idx - 1 + MENU_LEN) % MENU_LEN;
            if (downP)         menu_idx = (menu_idx + 1) % MENU_LEN;
            if (escP)          { menu_open = false; continue; }
            if (selP) {
                menu_open = false;
                const char* action = MENU_OPTS[menu_idx];
                if (strcmp(action, "Feed") == 0) {
                    pet.hunger = fminf(100, pet.hunger + 20);
                    pet.evo_points++;
                    _tone(1000, 100);
                } else if (strcmp(action, "Play") == 0) {
                    run_minigame(pet);
                } else if (strcmp(action, "Sleep") == 0) {
                    pet.energy = fminf(100, pet.energy + 50);
                    pet.hunger = fmaxf(0,   pet.hunger - 10);
                    _tone(600, 300);
                } else if (strcmp(action, "Medicine") == 0) {
                    if (pet.health < 100) {
                        pet.health = fminf(100, pet.health + 30);
                        _tone(900, 200);
                    } else {
                        _tone(300, 200);
                    }
                } else if (strcmp(action, "BLE Scan") == 0) {
                    scanning = true;
                    drawMain(pet, false, 0, MENU_OPTS, MENU_LEN, true);
                    pet.ble_nearby = ble_scan_passive();
                    pet.happiness  = fminf(100, pet.happiness + pet.ble_nearby * 2.0f);
                    last_ble = millis();
                    scanning = false;
                    _tone(1000, 80);
                } else if (strcmp(action, "WiFi Scan") == 0) {
                    scanning = true;
                    drawMain(pet, false, 0, MENU_OPTS, MENU_LEN, true);
                    float cong;
                    int n = wifi_scan_passive(cong);
                    pet.wifi_count = n;
                    pet.wifi_cong  = cong;
                    pet.happiness  = fminf(100, pet.happiness + n * 1.0f);
                    if      (cong < 30) pet.zone = ZONE_QUIET;
                    else if (cong < 70) pet.zone = ZONE_CITY;
                    else                 pet.zone = ZONE_CROWDED;
                    last_wifi = millis();
                    scanning = false;
                    _tone(1100, 80);
                } else if (strcmp(action, "Stats") == 0) {
                    show_stats(pet);
                } else if (strcmp(action, "Items") == 0) {
                    show_items(pet);
                } else if (strcmp(action, "Save & Exit") == 0) {
                    pet_save(pet);
                    _tone(800, 100);
                    break;
                }
            }
        } else {
            // Quick pet action: SEL = stroke pet (reduces stress, adds happiness)
            if (selP) {
                menu_open = true;
                _tone(600, 50);
            } else if (prevP) {
                // Quick stroke
                pet.happiness = fminf(100, pet.happiness + 5);
                pet.stress    = fmaxf(0,   pet.stress - 5);
                _tone(800, 60);
            }
            if (escP) break;
        }
    }

    pet_save(pet);
}

#endif // ARDUINO
