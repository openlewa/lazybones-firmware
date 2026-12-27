#pragma once
#include <MenuItemInterface.h>

class CalcMenu : public MenuItemInterface {
public:
    CalcMenu() : MenuItemInterface("Calculator") {}
    void optionsMenu(void);
    void drawIcon(float scale);
    bool hasTheme() { return false; }
    const String& themePath() override {
        static String empty;
        return empty;
    }
};
