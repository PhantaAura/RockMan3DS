#include "psx_mem.h"
#include <3ds.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

extern void psx_threads_init_tot(void);
extern void psx_gpu_init_3ds(void);
extern void psx_gpu_shutdown_3ds(void);
extern void psx_cd_init_index(const char *base_dir);
extern void psx_game_main(void);

static FILE *g_log_fp = NULL;
int g_3ds_show_log = 0; /* 0 = clean 3DS bottom HUD panel, 1 = live debug log */

void psx_logf(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if (g_3ds_show_log) {
        printf("%s\n", buf);
    }
    if (g_log_fp) {
        fprintf(g_log_fp, "%s\n", buf);
        fflush(g_log_fp);
    }
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    gfxInitDefault();
    consoleInit(GFX_BOTTOM, NULL);

    const char *base_dir = "sdmc:/3ds/Legends3DSDecomp";
    char log_path[256];
    snprintf(log_path, sizeof(log_path), "%s/boot.log", base_dir);
    g_log_fp = fopen(log_path, "w");

    psx_logf("=== MML3DS Decomp Port (Milestone 1) ===");
    psx_logf("g_psx_ram = %p .. %p (24-bit OT safe: %s)",
             (void *)g_psx_ram, (void *)(g_psx_ram + sizeof(g_psx_ram)),
             ((uintptr_t)(g_psx_ram + sizeof(g_psx_ram)) <= 0x00FF0000u) ? "YES" : "NO!");

    psx_cd_init_index(base_dir);

    char exe_path[256];
    snprintf(exe_path, sizeof(exe_path), "%s/ROCK_NEO.EXE", base_dir);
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
    if (g_log_fp) fclose(g_log_fp);
    gfxExit();
    return 0;
}
