#pragma once
#include <MenuItemInterface.h>

class HaVoiceMenu : public MenuItemInterface {
public:
    HaVoiceMenu() : MenuItemInterface("HA Voice") {}
    void optionsMenu(void);
    void drawIcon(float scale);
    bool hasTheme() { return false; }
    const String& themePath() override {
        static String empty;
        return empty;
    }
};
