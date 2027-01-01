/* Nintendo 3DS DualShock controller driver for Elysium (PS1 Mega Man Legends 2).
 * Supports Circle Pad (analog + menu D-pad), D-Pad, C-Stick, L/R, ZL/ZR,
 * and bottom-screen touch swipe camera turning (like KH 358/2 Days / RockMan3DS). */
#include <3ds.h>
#include <algorithm>
#include <cstdint>
#include <cstring>

extern "C" {
#include "game_platform/game_prefix.h"
#include "game_platform/game_frame.h"
#include "gameplay_state.h"
#include "input_buttons_functions.h"
#include "ps1_libpad.h"
extern int g_3ds_is_n3ds;
}

namespace {

uint8_t *g_buffers[2] = {nullptr, nullptr};
bool g_analog = true;
bool g_irrst_ready = false;
bool g_gyro_ready  = false;
float g_bot_touch_dx = 0.0f;
uint16_t g_bot_pad_pulse = 0;
bool g_bot_center_cam = false;
int g_btn_preset = 0;
int g_shoulder_mode = 0;
bool g_invert_cam_x = false;
bool g_lockon_toggle = false;
bool g_gyro_aim = false;
bool g_lockon_latched = false;
bool g_zr_prev = false;

/* PS1 DualShock active-low 16-bit button bitmasks:
 * Byte 2 (low byte):  0=Select 1=L3 2=R3 3=Start 4=Up 5=Right 6=Down 7=Left
 * Byte 3 (high byte): 0=L2 1=R2 2=L1 3=R1 4=Triangle 5=Circle 6=Cross 7=Square */
constexpr uint16_t PSX_SELECT   = 1u << 0;
constexpr uint16_t PSX_L3       = 1u << 1;
constexpr uint16_t PSX_R3       = 1u << 2;
constexpr uint16_t PSX_START    = 1u << 3;
constexpr uint16_t PSX_UP       = 1u << 4;
constexpr uint16_t PSX_RIGHT    = 1u << 5;
constexpr uint16_t PSX_DOWN     = 1u << 6;
constexpr uint16_t PSX_LEFT     = 1u << 7;
constexpr uint16_t PSX_L2       = 1u << 8;
constexpr uint16_t PSX_R2       = 1u << 9;
constexpr uint16_t PSX_L1       = 1u << 10;
constexpr uint16_t PSX_R1       = 1u << 11;
constexpr uint16_t PSX_TRIANGLE = 1u << 12;
constexpr uint16_t PSX_CIRCLE   = 1u << 13;
constexpr uint16_t PSX_CROSS    = 1u << 14;
constexpr uint16_t PSX_SQUARE   = 1u << 15;

uint8_t axis_from_cpad(int16_t v, bool invert)
{
    /* 3DS Circle Pad / C-Stick range is roughly -156..+156 */
    int scaled = (int)v * 127 / 145;
    if (invert) scaled = -scaled;
    if (scaled > -16 && scaled < 16) scaled = 0;
    scaled = std::clamp(scaled + 128, 0, 255);
    return (uint8_t)scaled;
}

}  // namespace

extern "C" void pad_3ds_apply_bot_actions(float touch_dx, uint16_t pad_pulse, bool center_cam,
                                          int btn_preset, int shoulder_mode, bool invert_cam_x, bool lockon_toggle, bool gyro_aim)
{
    g_bot_touch_dx   = touch_dx;
    g_bot_pad_pulse  = pad_pulse;
    g_bot_center_cam = center_cam;
    g_btn_preset     = btn_preset;
    g_shoulder_mode  = shoulder_mode;
    g_invert_cam_x   = invert_cam_x;
    g_lockon_toggle  = lockon_toggle;
    g_gyro_aim       = gyro_aim;
}

extern "C" void pad_3ds_shutdown(void)
{
    if (g_gyro_ready) {
        HIDUSER_DisableGyroscope();
        g_gyro_ready = false;
    }
    if (g_irrst_ready) {
        irrstExit();
        g_irrst_ready = false;
    }
}

extern "C" {

void PadInitDirect(unsigned char *port0, unsigned char *port1)
{
    g_buffers[0] = port0;
    g_buffers[1] = port1;
    if (!g_irrst_ready && R_SUCCEEDED(irrstInit())) {
        g_irrst_ready = true;
    }
    if (port0) {
        std::memset(port0, 0xFF, 8);
        port0[0] = 0x00;
        port0[1] = 0x73;
        port0[4] = port0[5] = port0[6] = port0[7] = 0x80;
    }
    if (port1) {
        std::memset(port1, 0xFF, 8);
    }
}

void PadStartCom(void) {}

int PadGetState(int port)
{
    return port == 0 ? 6 : 0;  /* PadStateStable */
}

int PadInfoMode(int port, int term, int)
{
    if (port != 0) return 0;
    return (term == 1 || term == 2) ? (g_analog ? 7 : 4) : 0;
}

int PadSetMainMode(int port, int offset, int)
{
    if (port == 0) {
        g_analog = (offset == 1);
    }
    return 1;
}

void PadSetAct(int, unsigned char *, int) {}
int PadSetActAlign(int, unsigned char *) { return 1; }

void ReadControllers(void)
{
    if (!g_buffers[0]) return;

    if (g_irrst_ready) irrstScanInput();
    const u32 kHeld = hidKeysHeld();
    circlePosition cpad{}, cstick{};
    hidCircleRead(&cpad);
    if (g_irrst_ready) irrstCstickRead(&cstick);
    else hidCstickRead(&cstick);

    /* Manage 3DS Gyroscope lazily only when enabled in Options */
    if (g_gyro_aim && !g_gyro_ready) {
        if (R_SUCCEEDED(HIDUSER_EnableGyroscope())) g_gyro_ready = true;
    } else if (!g_gyro_aim && g_gyro_ready) {
        HIDUSER_DisableGyroscope();
        g_gyro_ready = false;
    }

    uint16_t pressed = 0;
    const bool in_play = PlayerHasControl() != 0;

    /* Face buttons (respects Options preset: 0=3DS Std, 1=Swap A/B, 2=Shooter) */
    if (g_btn_preset == 1) {
        if (kHeld & KEY_B) pressed |= PSX_CROSS;
        if (kHeld & KEY_A) pressed |= PSX_CIRCLE;
        if (kHeld & KEY_Y) pressed |= PSX_SQUARE;
        if (kHeld & KEY_X) pressed |= PSX_TRIANGLE;
    } else if (g_btn_preset == 2) {
        if (kHeld & KEY_B) pressed |= PSX_CROSS;
        if (kHeld & KEY_X) pressed |= PSX_CIRCLE;
        if (kHeld & KEY_R) pressed |= PSX_SQUARE;
        if (kHeld & KEY_A) pressed |= PSX_TRIANGLE;
    } else {
        if (kHeld & KEY_A) pressed |= PSX_CROSS;     /* Confirm / Jump */
        if (kHeld & KEY_B) pressed |= PSX_CIRCLE;    /* Cancel / Special Weapon */
        if (kHeld & KEY_Y) pressed |= PSX_SQUARE;    /* Buster / Shoot */
        if (kHeld & KEY_X) pressed |= PSX_TRIANGLE;  /* Action / Examine */
    }

    /* Shoulders + Old 3DS Lock-On Ergonomics (RockMan3DS v1.5.1):
     * On Old 3DS (no ZL/ZR) in default shoulder mode during gameplay, R acts as Lock-On (R2)
     * so Old 3DS players have a physical Lock-On button, while L+touch swipe handle camera! */
    const bool old_lock_layout = (!g_3ds_is_n3ds && g_shoulder_mode == 0 && g_btn_preset != 2 && in_play);
    if (kHeld & KEY_L) pressed |= PSX_L1;
    if (g_btn_preset != 2 && !old_lock_layout && (kHeld & KEY_R)) pressed |= PSX_R1;
    if (kHeld & KEY_ZL) pressed |= PSX_L2;
    bool lock_now = ((kHeld & KEY_ZR) != 0) || (old_lock_layout && (kHeld & KEY_R) != 0);
    if (g_lockon_toggle && in_play) {
        if (lock_now && !g_zr_prev) g_lockon_latched = !g_lockon_latched;
        if (g_lockon_latched) pressed |= PSX_R2;
    } else {
        g_lockon_latched = false;
        if (lock_now) pressed |= PSX_R2;
    }
    g_zr_prev = lock_now;

    /* Start / Select */
    if (kHeld & KEY_START)  pressed |= PSX_START;
    if (kHeld & KEY_SELECT) pressed |= PSX_SELECT;

    /* D-Pad */
    if (kHeld & KEY_DUP)    pressed |= PSX_UP;
    if (kHeld & KEY_DDOWN)  pressed |= PSX_DOWN;
    if (kHeld & KEY_DLEFT)  pressed |= PSX_LEFT;
    if (kHeld & KEY_DRIGHT) pressed |= PSX_RIGHT;

    /* Circle Pad -> Left Analog Stick (and D-Pad in menus) */
    uint8_t lx = axis_from_cpad(cpad.dx, false);
    uint8_t ly = axis_from_cpad(cpad.dy, true);
    if (!in_play) {
        if (cpad.dx < -48) pressed |= PSX_LEFT;
        if (cpad.dx >  48) pressed |= PSX_RIGHT;
        if (cpad.dy >  48) pressed |= PSX_UP;
        if (cpad.dy < -48) pressed |= PSX_DOWN;
    }

    /* C-Stick / Circle Pad Pro + Optional Gyroscope + BotUI Touch Swipe Camera */
    int rx_raw = cstick.dx;
    int ry_raw = cstick.dy;
    if (g_gyro_ready && in_play) {
        angularRate gyro{};
        hidGyroRead(&gyro);
        int gx = gyro.y / 14;
        int gy = gyro.x / 14;
        if (gx > 12 || gx < -12) rx_raw += gx;
        if (gy > 12 || gy < -12) ry_raw += gy;
    }
    uint8_t rx = axis_from_cpad((int16_t)std::clamp(rx_raw, -156, 156), g_invert_cam_x);
    uint8_t ry = axis_from_cpad((int16_t)std::clamp(ry_raw, -156, 156), true);
    int cam_turn = (g_invert_cam_x ? -rx_raw : rx_raw);
    if (cam_turn < -36) pressed |= PSX_L1;
    if (cam_turn >  36) pressed |= PSX_R1;
    if (in_play) {
        float tdx = g_invert_cam_x ? -g_bot_touch_dx : g_bot_touch_dx;
        if (tdx <= -2.0f) pressed |= PSX_L1;
        else if (tdx >= 2.0f) pressed |= PSX_R1;
    }
    if (g_bot_center_cam) pressed |= PSX_R3;
    pressed |= g_bot_pad_pulse;
    g_bot_touch_dx = 0.0f;
    g_bot_pad_pulse = 0;
    g_bot_center_cam = false;

    uint16_t raw = (uint16_t)~pressed;
    uint8_t *buf = g_buffers[0];
    buf[0] = 0x00;                          /* Status: OK */
    buf[1] = g_analog ? 0x73 : 0x41;        /* DualShock Analog (73) / Digital (41) */
    buf[2] = (uint8_t)(raw & 0xFFu);
    buf[3] = (uint8_t)(raw >> 8);
    buf[4] = rx;
    buf[5] = ry;
    buf[6] = lx;
    buf[7] = ly;
}

void UsePlayerControls(uint16_t *buttons)
{
    if (g_gameplayState.gameMode != 2) {
        std::copy_n(g_defaultButtons[3], 16, buttons);
    }
}

}  // extern "C"
