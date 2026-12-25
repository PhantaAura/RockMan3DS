#include "psx_mem.h"
#include "psx_botui.h"
#include <3ds.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>

extern void psx_threads_init_tot(void);
extern void psx_gpu_init_3ds(void);
extern void psx_gpu_shutdown_3ds(void);
extern void psx_cd_init_index(const char *base_dir);
extern void psx_snd_set_paused(int paused);
extern void psx_game_main(void);

static aptHookCookie g_apt_hook;
static void on_apt_hook(APT_HookType hook, void *param) {
    (void)param;
    if (hook == APTHOOK_ONSUSPEND || hook == APTHOOK_ONSLEEP) {
        psx_snd_set_paused(1);
    } else if (hook == APTHOOK_ONRESTORE || hook == APTHOOK_ONWAKEUP) {
        psx_snd_set_paused(0);
    }
}

static FILE *g_log_fp = NULL;

void psx_logf(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    psx_botui_push_log(buf);
    if (g_log_fp) {
        fprintf(g_log_fp, "%s\n", buf);
        /* Avoid synchronous SD flush stutter during gameplay; only flush boot/errors */
        if (strncmp(buf, "ERR", 3) == 0 || strncmp(buf, "WARN", 4) == 0 || strncmp(buf, "===", 3) == 0) {
            fflush(g_log_fp);
        }
    }
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    osSetSpeedupEnable(true); /* Enable New 3DS 804 MHz + L2 cache (safe no-op on Old 3DS) */
    gfxInitDefault();
    gfxSet3D(true);
    aptHook(&g_apt_hook, on_apt_hook, NULL);

    const char *base_dir = "sdmc:/3ds/RockMan3DS";
    char mods_dir[256];
    snprintf(mods_dir, sizeof(mods_dir), "%s/mods", base_dir);
    mkdir(mods_dir, 0777);

    char log_path[256];
    snprintf(log_path, sizeof(log_path), "%s/boot.log", base_dir);
    g_log_fp = fopen(log_path, "w");

    psx_logf("=== RockMan3DS (Native 3DS Decomp Port) ===");
    psx_logf("g_psx_ram = %p .. %p (24-bit OT safe: %s)",
             (void *)g_psx_ram, (void *)(g_psx_ram + sizeof(g_psx_ram)),
             ((uintptr_t)(g_psx_ram + sizeof(g_psx_ram)) <= 0x00FF0000u) ? "YES" : "NO!");

    psx_cd_init_index(base_dir);

    char exe_path[256];
    snprintf(exe_path, sizeof(exe_path), "%s/mods/ROCK_NEO.EXE", base_dir);
    FILE *mod_exe = fopen(exe_path, "rb");
    if (mod_exe) {
        fclose(mod_exe);
        psx_logf("MOD override: ROCK_NEO.EXE");
    } else {
        snprintf(exe_path, sizeof(exe_path), "%s/ROCK_NEO.EXE", base_dir);
    }
    PsxRelocStats st;
    if (!psx_mem_load_rock_neo(exe_path, &st)) {
        psx_logf("Place your ROCK_NEO.EXE at %s", exe_path);
        psx_logf("Press START to exit.");
        while (aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown() & KEY_START) break;
            gfxFlushBuffers();
            gfxSwapBuffers();
            gspWaitForVBlank();
        }
        if (g_log_fp) fclose(g_log_fp);
        gfxExit();
        return 1;
    }

    psx_threads_init_tot();
    psx_gpu_init_3ds();
    psx_logf("Entering ROCK_NEO.EXE main()...");
    psx_game_main();

    psx_gpu_shutdown_3ds();
    aptUnhook(&g_apt_hook);
    if (g_log_fp) fclose(g_log_fp);
    gfxExit();
    return 0;
}
