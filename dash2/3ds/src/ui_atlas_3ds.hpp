#pragma once
/* Clean minimal geometric UI symbols — exact port of RockMan3DS v1.5.2's ui_symbols.h.
 * All game characters, weapons, items, digits, and scrolling backgrounds are decoded
 * directly from the user's own legal Mega Man Legends 2 PS1 disc at runtime (BYOG). */
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace od::rm2 {

enum UiSym : int {
    SYM_FOLD   = 0,
    SYM_COG    = 1,
    SYM_BUG    = 2,
    SYM_RADIO  = 3,
    SYM_TARGET = 4,
    SYM_EYE    = 5,
    SYM_LOCK   = 6,
    SYM_PIN    = 7,
};

/* Exact RockMan3DS v1.5.2 2x supersampled geometric UI glyphs (PICA200 GPU_RGBA8: 0xRRGGBBAA). */
inline uint32_t uiSymbolPixel(int symbol, int x, int y) {
    uint32_t ink = 0x111D3AFFu, slate = 0x365879FFu, paper = 0xFFF8E4FFu, light = 0xA7B7CBFFu;
    int a = std::abs(x), b = std::abs(y), r = x * x + y * y;
    if (symbol == SYM_FOLD) {
        x += y / 6;
        if (std::abs(x) > 26) return 0;
        int d = x < -9 ? x + 26 : (x < 9 ? 9 - x : x - 9);
        int h = std::abs(y + 4 - d / 2);
        if (h > 18) return 0;
        if (h >= 15 || std::abs(x) > 23 || std::abs(std::abs(x) - 9) < 2) return ink;
        if (std::abs(x + 16) < 4 && std::abs(y + 5) < 4) return 0xD1703CFFu;
        if (y == d / 2 + 1) return light;
        return std::abs(x) < 9 ? 0xC8C1ACFFu : paper;
    }
    if (symbol == SYM_COG) {
        if (r < 49) return 0;
        float t = std::cos(8.0f * std::atan2(float(y), float(x)));
        int edge = t > 0.0f ? 26 : 20;
        if (r > edge * edge) return 0;
        if (r < 100 || r > (edge - 3) * (edge - 3)) return ink;
        return y < -8 ? 0xF0F2F5FFu : light;
    }
    if (symbol == SYM_BUG) {
        ink = light;
        paper = 0x111D3AFFu;
        if (y < -13 && std::abs(a + y + 7) < 3 && a < 15) return ink;
        if (a < 11 && y < -6 && y >= -17) return ink;
        if (a <= 15 && y >= -6 && (y < 9 || x * x + (y - 9) * (y - 9) < 225))
            return (a < 2 && y > 0) ? paper : ink;
        if (a < 24 && (b < 2 || std::abs(b - a + 6) < 2)) return ink;
    }
    if (symbol == SYM_TARGET || symbol == SYM_LOCK) {
        ink = 0xF0F2F5FFu;
        if (symbol == SYM_LOCK && a < 23 && b < 22 && (a >= 19 || b >= 18) && a > 10 && b > 9) return ink;
        if (symbol == SYM_TARGET && ((a < 3 && b < 28) || (b < 3 && a < 28)) && r > 100) return ink;
        if ((r >= (symbol == SYM_TARGET ? 225 : 81) && r <= (symbol == SYM_TARGET ? 361 : 169)) || r < 25) return ink;
    }
    if (symbol == SYM_EYE) {
        int h = 15 - x * x / 36;
        if (a > 24 || h < 0) return 0;
        if (b <= h) return (b > h - 5 || r < 66) ? ink : paper;
    }
    if (symbol == SYM_RADIO) {
        if ((x + 10) * (x + 10) + (y + 23) * (y + 23) < 35) return r > 0 ? 0xE1782AFFu : ink;
        if (std::abs(x + 10) < 3 && y < -7 && y > -20) return ink;
        if (a <= 23 && y >= -9 && y <= 23) {
            if (a > 19 || y < -5 || y > 19) return ink;
            if (a < 13 && y >= 0 && y <= 14) return (a < 10 && y >= 3 && y <= 11) ? 0x70AF99FFu : ink;
            return y < 3 ? light : slate;
        }
    }
    if (symbol == SYM_PIN) {
        int q = x * x + (y + 8) * (y + 8);
        if (q < 28) return 0;
        if (q < 200 || (y >= -3 && y <= 23 && a <= (23 - y) / 2)) return 0xA7B7CBFFu;
    }
    return 0;
}

} // namespace od::rm2
