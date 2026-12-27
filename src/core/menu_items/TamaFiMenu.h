#pragma once
#include <MenuItemInterface.h>

class TamaFiMenu : public MenuItemInterface {
public:
    TamaFiMenu() : MenuItemInterface("TamaFi") {}
    void optionsMenu(void);
    void drawIcon(float scale);
    bool hasTheme() { return false; }
    const String& themePath() override {
        static String empty;
        return empty;
    }
};
