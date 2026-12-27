#include "HaVoiceMenu.h"
#include "core/display.h"
#include "modules/ha_voice/ha_voice.h"

void HaVoiceMenu::optionsMenu() {
    ha_voice_run();
}

void HaVoiceMenu::drawIcon(float scale) {
    clearIconArea();
    int cx = iconCenterX;
    int cy = iconCenterY;
    int s  = (int)(scale * 24);

    // Microphone body
    int mw = max(4, s / 3);
    int mh = s;
    tft.fillRoundRect(cx - mw / 2, cy - mh / 2, mw, mh, mw / 2, bruceConfig.priColor);

    // Microphone arc (stands)
    tft.drawArc(cx, cy + mh / 4, s * 2 / 3, s / 2, 0, 180, bruceConfig.priColor, bruceConfig.bgColor);

    // Stand line
    tft.drawLine(cx, cy + mh / 4 + s * 2 / 3, cx, cy + mh / 2 + s * 2 / 3 + 4, bruceConfig.priColor);

    // WiFi "signal" waves to hint at Home Assistant
    tft.drawArc(cx + s, cy - s / 2, s / 3, s / 4, 300, 60, bruceConfig.priColor, bruceConfig.bgColor);
    tft.drawArc(cx + s, cy - s / 2, s * 2 / 3, s / 2, 310, 50, bruceConfig.priColor, bruceConfig.bgColor);
}
