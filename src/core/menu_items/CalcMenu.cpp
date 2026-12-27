#include "CalcMenu.h"
#include "core/display.h"
#include "modules/calculator/calculator.h"

void CalcMenu::optionsMenu() {
    calculator_run();
}

void CalcMenu::drawIcon(float scale) {
    clearIconArea();
    int cx = iconCenterX;
    int cy = iconCenterY;
    int s = (int)(scale * 28);

    // Pocket-calculator silhouette
    tft.fillRoundRect(cx - s / 2, cy - s * 2 / 3, s, s * 4 / 3, 3 * scale, bruceConfig.priColor);

    // Screen area
    int sx = cx - s / 2 + 3;
    int sy = cy - s * 2 / 3 + 3;
    int sw = s - 6;
    int sh = s / 3;
    tft.fillRect(sx, sy, sw, sh, bruceConfig.bgColor);

    // Buttons: 3×3 grid of dots
    int bx = cx - s / 2 + 4;
    int by = cy - s * 2 / 3 + sh + 8;
    int bs = max(2, (int)(scale * 2));
    int gap = (s - 8) / 3;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            tft.fillRect(bx + c * gap, by + r * gap, bs + 1, bs + 1, bruceConfig.bgColor);
}
