#include "psx_mem.h"
#include "psx_botui.h"
#include "report_format.h"
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>

extern void psx_threads_init_tot(void);
extern bool psx_gpu_init_3ds(void);
extern void psx_gpu_shutdown_3ds(void);
extern const char *psx_cd_missing_asset(void);
extern void psx_cd_init_index(const char *base_dir);
extern void psx_cd_set_paused(int paused);
extern void psx_cd_shutdown(void);
extern void psx_pad_shutdown(void);
extern void psx_snd_set_paused(int paused);
extern void SsQuit(void);
extern void psx_game_main(void);

static aptHookCookie g_apt_hook;
static int g_apt_hooked = 0;
extern void psx_interp60_reset(void);
/* libctru calls ONRESTORE before aptDspWakeup. Keep audio stopped
 * until aptMainLoop returns, including nested HOME and lid events. */
static unsigned suspended;
static bool resume_pending;
static void on_apt_hook(APT_HookType hook, void *param) {
    (void)param;
    if (hook == APTHOOK_ONSUSPEND || hook == APTHOOK_ONSLEEP) {
        unsigned old = suspended;
        suspended |= hook == APTHOOK_ONSUSPEND ? 1u : 2u;
        if (old || resume_pending) return;
        psx_interp60_reset();
        psx_ui_cancel_update();
        psx_ui_restore_light();
        psx_snd_set_paused(1);
        psx_cd_set_paused(1);
    } else if (hook == APTHOOK_ONRESTORE || hook == APTHOOK_ONWAKEUP) {
        unsigned bit = hook == APTHOOK_ONRESTORE ? 1u : 2u;
        if (!(suspended & bit)) return;
        suspended &= ~bit;
        resume_pending = true;
    }
}

bool psx_app_pump(void) {
    if (g_3ds_quit_requested || !aptMainLoop()) return false;
    if (!suspended && resume_pending) {
        resume_pending = false;
        psx_cd_set_paused(0);
        psx_snd_set_paused(0);
        psx_botui_invalidate();
    }
    return true;
}

static int fatal_exit;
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
        /* Flush boot, errors, warnings, stage activations, periodic telemetry, and saves so crash logs are complete */
        if (strncmp(buf, "ERR", 3) == 0 || strncmp(buf, "WARN", 4) == 0 ||
            strncmp(buf, "===", 3) == 0 || strncmp(buf, "OVL ", 4) == 0 ||
            strncmp(buf, "MC ", 3) == 0 || strncmp(buf, "DATA ANY", 8) == 0 ||
            strncmp(buf, "Update ", 7) == 0 || strncmp(buf, "FRAME ", 6) == 0) {
            fflush(g_log_fp);
        }
    }
}

bool psx_flush_log(void) {
    return g_log_fp && fflush(g_log_fp)==0 && !ferror(g_log_fp);
}

static void on_exit_flush_log(void) {
    if (g_log_fp) {
        fflush(g_log_fp);
        fclose(g_log_fp);
        g_log_fp = NULL;
    }
}

void psx_app_exit_clean(void) {
    psx_ui_cancel_update();
    SsQuit();
    psx_cd_shutdown();
    psx_pad_shutdown();
    psx_gpu_shutdown_3ds();
    if (g_apt_hooked) {
        aptUnhook(&g_apt_hook);
        g_apt_hooked = 0;
    }
    if(g_log_fp && !fatal_exit)fputs(CLEAN_END "\n",g_log_fp);
    on_exit_flush_log();
    gfxExit();
    exit(0);
}

static void show_fatal_error_and_wait(const char *msg) {
    /* Use Nintendo 3DS's official native system Error Applet dialog */
    char full[512];
    snprintf(full, sizeof(full),
             "RockMan3DS\n\n%s\n\nUse the RockMan3DS Web Builder to extract your legal USA (SLUS-00603) disc files into sdmc:/3ds/RockMan3DS/.\n\nSee sdmc:/3ds/RockMan3DS/boot.log for details.",
             msg);
    errorConf err;
    errorInit(&err, ERROR_TEXT_WORD_WRAP, CFG_LANGUAGE_EN);
    errorText(&err, full);
    errorDisp(&err);
}

void psx_runtime_error(const char *reason) {
    fatal_exit=1;
    psx_ui_restore_light();
    psx_logf("ERR: %s", reason);
    psx_snd_set_paused(1);
    errorConf err;
    errorInit(&err, ERROR_TEXT_WORD_WRAP, CFG_LANGUAGE_EN);
    errorText(&err, reason);
    errorDisp(&err);
    psx_app_exit_clean();
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    osSetSpeedupEnable(true); /* Enable New 3DS 804 MHz + L2 cache (safe no-op on Old 3DS) */
    gfxInitDefault();
    u8 model = 0xff;
    if (R_SUCCEEDED(cfguInit())) {
        CFGU_GetSystemModel(&model);
        cfguExit();
    }
    g_3ds_stereo_enabled = model != CFG_MODEL_2DS && model != CFG_MODEL_N2DSXL;
    gfxSet3D(g_3ds_stereo_enabled);
    aptHook(&g_apt_hook, on_apt_hook, NULL);
    g_apt_hooked = 1;

    const char *base_dir = "sdmc:/3ds/RockMan3DS";
    char mods_dir[256];
    snprintf(mods_dir, sizeof(mods_dir), "%s/mods", base_dir);
    mkdir(mods_dir, 0777);

    static const char *logs[] = {"boot.log", "boot_prev.log", "boot_prev2.log",
                                 "boot_prev3.log", "boot_prev4.log"};
    char log_path[256], from[256], to[256];
    snprintf(log_path,sizeof log_path,"%s/%s",base_dir,logs[0]);
    struct stat log_st;
    if (stat(log_path,&log_st)==0 && log_st.st_size>0) {
        for (int i=4;i>0;--i) {
            snprintf(from,sizeof from,"%s/%s",base_dir,logs[i-1]);
            snprintf(to,sizeof to,"%s/%s",base_dir,logs[i]);
            if (stat(from,&log_st)!=0) continue;
            if (i==4 && stat(to,&log_st)==0 && remove(to)!=0) break;
            if (rename(from,to)!=0) break;
        }
    }
    /* If rotation failed, append instead of destroying crash evidence. */
    g_log_fp = fopen(log_path,"a");
    atexit(on_exit_flush_log);

    bool is_n3ds = false;
    APT_CheckNew3DS(&is_n3ds);
    psx_logf("=== RockMan3DS " UI_VERSION " ===");
    psx_logf("Model: %s | linearFree=%u KB", is_n3ds ? "New 3DS (804MHz+L2)" : "Old 3DS (268MHz)",
             (unsigned)(linearSpaceFree() / 1024u));
    psx_logf("g_psx_ram = %p .. %p (24-bit OT safe: %s)",
             (void *)g_psx_ram, (void *)(g_psx_ram + sizeof(g_psx_ram)),
             ((uintptr_t)(g_psx_ram + sizeof(g_psx_ram)) <= 0x00FF0000u) ? "YES" : "NO!");

    psx_cd_init_index(base_dir);
    extern int psx_language_pack(void);
    int language=psx_language_pack();
    if(language<0){
        show_fatal_error_and_wait("Incomplete language pack. Replace or rename the language folder.");
        aptUnhook(&g_apt_hook);
        gfxExit();
        return 1;
    }

    const char *missing = psx_cd_missing_asset();
    if (missing) {
        char msg[256];
        snprintf(msg, sizeof(msg), "Missing or incomplete: %s\nRe-extract game data. Keep your saves folder.", missing);
        psx_logf("ERR: %s", msg);
        show_fatal_error_and_wait(msg);
        aptUnhook(&g_apt_hook);
        gfxExit();
        return 1;
    }

    char exe_path[256];
    snprintf(exe_path, sizeof(exe_path), "%s/mods/ROCK_NEO.EXE", base_dir);
    FILE *mod_exe = language ? NULL : fopen(exe_path, "rb");
    if(language){
        snprintf(exe_path,sizeof(exe_path),"%s/language/ROCK_NEO.EXE",base_dir);
        psx_logf("Using local language pack");
    }else if (mod_exe) {
        fclose(mod_exe);
        psx_logf("MOD override: ROCK_NEO.EXE");
    } else {
        snprintf(exe_path, sizeof(exe_path), "%s/ROCK_NEO.EXE", base_dir);
    }
    PsxRelocStats st;
    if (!psx_mem_load_rock_neo(exe_path, &st)) {
        psx_logf("ERR: Place valid USA SLUS-00603 ROCK_NEO.EXE at %s", exe_path);
        show_fatal_error_and_wait("Missing or corrupt ROCK_NEO.EXE in sdmc:/3ds/RockMan3DS/");
        aptUnhook(&g_apt_hook);
        gfxExit();
        return 1;
    }

    psx_threads_init_tot();
    if (!psx_gpu_init_3ds()) {
        psx_logf("ERR: GPU init failed; aborting cleanly before game entry");
        show_fatal_error_and_wait("PICA200 GPU / linear RAM initialization failed.");
        psx_gpu_shutdown_3ds();
        aptUnhook(&g_apt_hook);
        gfxExit();
        return 1;
    }
    psx_logf("Entering ROCK_NEO.EXE main()...");
    psx_game_main();

    psx_app_exit_clean();
    return 0;
}
