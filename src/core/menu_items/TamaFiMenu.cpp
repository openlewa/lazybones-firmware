#include "TamaFiMenu.h"
#include "core/display.h"
#include "modules/tamafi/tamafi.h"

void TamaFiMenu::optionsMenu() {
    tamafi_run();
}

void TamaFiMenu::drawIcon(float scale) {
    clearIconArea();
    int cx = iconCenterX;
    int cy = iconCenterY;
    int s  = (int)(scale * 22);

    // Pet body
    tft.fillRoundRect(cx - s, cy - s, s * 2, s * 2, s / 2, bruceConfig.priColor);

    // Eyes (open)
    tft.fillRect(cx - s / 2 - 2, cy - s / 4, 4, 4, bruceConfig.bgColor);
    tft.fillRect(cx + s / 2 - 2, cy - s / 4, 4, 4, bruceConfig.bgColor);

    // Smile
    tft.drawLine(cx - s / 2, cy + s / 3,     cx,       cy + s / 2, bruceConfig.bgColor);
    tft.drawLine(cx,          cy + s / 2,     cx + s / 2, cy + s / 3, bruceConfig.bgColor);

    // WiFi "arcs" above pet head to hint at radio sensing
    tft.drawArc(cx, cy - s, (int)(s * 0.9), (int)(s * 0.7), 220, 320, bruceConfig.priColor, bruceConfig.bgColor);
    tft.drawArc(cx, cy - s, (int)(s * 1.3), (int)(s * 1.1), 230, 310, bruceConfig.priColor, bruceConfig.bgColor);
}
