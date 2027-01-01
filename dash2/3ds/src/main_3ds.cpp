#include "online/preview.h"
extern "C" void dash_cancel(), dash_shutdown(), dash_model(unsigned);
/* Elysium-3DS: Native Nintendo 3DS Port of PS1 Mega Man Legends 2
 * Based on BlackhawkGT/Elysium (GPL-3.0). BYOG — loads from user's legal PS1 disc. */
#include <3ds.h>
#include <cstdio>
#include <sys/stat.h>
#include <cstdlib>
#include <cstring>
#include <string>

/* Satisfy packet_memory.cpp's debug address helper */
std::string describe_address(const void *addr)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "0x%08lX", (unsigned long)(uintptr_t)addr);
    return buf;
}

#include "ps1_library/sound_library.h"

extern "C" {
#include "game_platform/game_frame.h"

void elysium_log_open(const char *path);
void elysium_log_close(void);
void elysium_logf(const char *fmt, ...);
void elysium_set_widescreen(int wide);

bool gpu_3ds_init(void);
void gpu_3ds_tick_botui(void);
void gpu_3ds_post_update(void);
void gpu_3ds_restore_backlight(void);
void gpu_3ds_invalidate_botui(void);
void gpu_3ds_shutdown(void);
void gpu_3ds_add_sleep_ticks(u64 ticks);
bool disc_3ds_mount(char *err_buf, size_t err_sz);
bool snd_3ds_init(void);
void snd_3ds_set_paused(bool paused);
void snd_3ds_shutdown(void);
void pad_3ds_shutdown(void);

extern int g_3ds_is_n3ds;
extern int g_3ds_stereo_enabled;
}

/* Override SDL_GetTicks() from our 3ds/include/SDL3/SDL.h shim */
extern "C" uint64_t SDL_GetTicks(void) { return osGetTime(); }

static aptHookCookie g_apt_hook;
static bool g_apt_hooked = false;
static volatile bool g_resync_timer = false;

static void on_apt_hook(APT_HookType hook, void *)
{
    if (hook == APTHOOK_ONSUSPEND || hook == APTHOOK_ONSLEEP) {
        dash_cancel();
        gpu_3ds_restore_backlight();
        snd_3ds_set_paused(true);
    } else if (hook == APTHOOK_ONRESTORE || hook == APTHOOK_ONWAKEUP) {
        snd_3ds_set_paused(false);
        gpu_3ds_invalidate_botui();
        g_resync_timer = true;
    }
}

static void show_fatal_error(const char *msg)
{
    elysium_logf("FATAL: %s", msg);
    /* Official Nintendo 3DS native Error Applet dialog (just like RockMan3DS) */
    char full[512];
    std::snprintf(full, sizeof(full),
                  "Elysium-3DS (Mega Man Legends 2)\n\n%s\n\n"
                  "Place your legal PS1 disc (.cue + .bin or .iso) in sdmc:/3ds/RockManDash2/.\n\n"
                  "See sdmc:/3ds/RockManDash2/boot.log for details.",
                  msg);
    errorConf err;
    errorInit(&err, ERROR_TEXT_WORD_WRAP, CFG_LANGUAGE_EN);
    errorText(&err, full);
    errorDisp(&err);
}

int main(int, char **)
{
    /* Enable New 3DS 804 MHz + L2 cache (safe no-op on Old 3DS) */
    bool is_n3ds = false;
    APT_CheckNew3DS(&is_n3ds);
    g_3ds_is_n3ds = is_n3ds ? 1 : 0;
    osSetSpeedupEnable(true);

    gfxInitDefault();
    u8 model = 0xFF;
    if (R_SUCCEEDED(cfguInit())) {
        CFGU_GetSystemModel(&model);
        cfguExit();
    }
    dash_model(model);
    bool has_3d = (model != CFG_MODEL_2DS && model != CFG_MODEL_N2DSXL);
    g_3ds_stereo_enabled = has_3d ? 1 : 0;
    gfxSet3D(has_3d);

    aptHook(&g_apt_hook, on_apt_hook, nullptr);
    g_apt_hooked = true;

    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/RockManDash2", 0777);
    elysium_log_open("sdmc:/3ds/RockManDash2/boot.log");
    elysium_logf("=== RockManDash2 " DASH_VERSION " ===");
    elysium_logf("=== Elysium-3DS (PS1 MML2 Decomp Port) boot [n3ds=%d model=%u 3d=%d] ===",
                 g_3ds_is_n3ds, (unsigned)model, has_3d ? 1 : 0);

    char err[256] = {};
    if (!disc_3ds_mount(err, sizeof(err))) {
        show_fatal_error(err);
        if (g_apt_hooked) { aptUnhook(&g_apt_hook); g_apt_hooked = false; }
        gfxExit();
        elysium_log_close();
        return 1;
    }

    elysium_set_widescreen(1);

    if (!gpu_3ds_init()) {
        show_fatal_error("Failed to initialize citro3d PICA200 GPU.");
        gpu_3ds_shutdown();
        if (g_apt_hooked) { aptUnhook(&g_apt_hook); g_apt_hooked = false; }
        gfxExit();
        elysium_log_close();
        return 1;
    }

    if (!snd_3ds_init()) {
        /* Non-fatal native notice so users never wonder why audio is silent without dspfirm.cdc */
        errorConf warn;
        errorInit(&warn, ERROR_TEXT_WORD_WRAP, CFG_LANGUAGE_EN);
        errorText(&warn,
                  "Audio Unavailable (Missing DSP Firmware)\n\n"
                  "sdmc:/3ds/dspfirm.cdc was not found, so the game will run without sound.\n\n"
                  "To enable audio on your 3DS:\n"
                  "Open Rosalina Menu (L + Down + Select) -> Miscellaneous options -> Dump DSP firmware, then relaunch.");
        errorDisp(&warn);
    }

    elysium_logf("Calling game_start()...");
    game_start();
    elysium_logf("game_start() returned; entering locked 30 FPS main loop");

    u64 next_frame_tick = svcGetSystemTick();

    while (aptMainLoop() && !game_quit_requested()) {
        if (g_resync_timer) {
            next_frame_tick = svcGetSystemTick();
            g_resync_timer = false;
        }
        hidScanInput();
        u32 kHeld = hidKeysHeld();
        if ((kHeld & (KEY_START | KEY_SELECT | KEY_L | KEY_R)) == (KEY_START | KEY_SELECT | KEY_L | KEY_R)) {
            elysium_logf("Quick-exit chord pressed");
            break;
        }

        gpu_3ds_tick_botui();
        game_update();
        gpu_3ds_post_update();
        sound_library::advance(game_frame_length());
        sound_library::send();
        game_draw();

        /* Exact PS1 frame pacing: 30 FPS (g_ticksPerFrame == 2) or 60 FPS (1) */
        int ticks = game_frame_length();
        u64 step_ticks = (u64)ticks * (SYSCLOCK_ARM11 / 60ULL);
        next_frame_tick += step_ticks;
        u64 now = svcGetSystemTick();
        if (now < next_frame_tick) {
            u64 sleep_ticks = next_frame_tick - now;
            gpu_3ds_add_sleep_ticks(sleep_ticks);
            s64 ns = (s64)(sleep_ticks * 1000000000ULL / SYSCLOCK_ARM11);
            if (ns > 500000LL) {
                svcSleepThread(ns - 250000LL);
            }
        } else if (now - next_frame_tick > step_ticks * 2ULL) {
            /* Resync after loading spike without catching up in fast-forward */
            next_frame_tick = now;
        }
    }

    elysium_logf("Shutting down cleanly...");
    dash_shutdown();
    snd_3ds_shutdown();
    pad_3ds_shutdown();
    gpu_3ds_shutdown();
    if (g_apt_hooked) { aptUnhook(&g_apt_hook); g_apt_hooked = false; }
    gfxExit();
    elysium_logf("SESSION EXIT OK");
    elysium_log_close();
    return 0;
}
