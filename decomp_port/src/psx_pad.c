#include <3ds.h>
#include "psx_mem.h"
#include "psyq/libapi.h"
#include "pad.h"
#include "game.h"
#include <stdio.h>
#include <string.h>

extern uint32_t psx_gpu_frame_count(void);
extern int g_3ds_widescreen;
extern int g_3ds_show_log;

static uint8_t *g_pad_buf_a = NULL;
static long g_pad_len_a = 0;
static uint8_t *g_pad_buf_b = NULL;
static long g_pad_len_b = 0;
static int g_pad_started = 0;
static int g_irrst_ready = 0;
static int g_autopress_mode = -1; /* 0=off, 1=title, 2=newgame */
static uint32_t g_last_hud_frame = 0xFFFFFFFFu;
static int g_hud_dirty = 1;

long InitPAD(char *bufA, long lenA, char *bufB, long lenB) {
    g_pad_buf_a = (uint8_t *)bufA;
    g_pad_len_a = lenA;
    g_pad_buf_b = (uint8_t *)bufB;
    g_pad_len_b = lenB;
    if (g_pad_buf_a && g_pad_len_a >= 8) {
        g_pad_buf_a[0] = 0x00; /* connected */
        g_pad_buf_a[1] = 0x41; /* digital pad */
        g_pad_buf_a[2] = 0xFF;
        g_pad_buf_a[3] = 0xFF;
        memset(g_pad_buf_a + 4, 0x80, 4);
    }
    if (g_pad_buf_b && g_pad_len_b >= 8) {
        g_pad_buf_b[0] = 0xFF; /* disconnected */
        g_pad_buf_b[1] = 0xFF;
        g_pad_buf_b[2] = 0xFF;
        g_pad_buf_b[3] = 0xFF;
    }
    if (!g_irrst_ready) {
        if (R_SUCCEEDED(irrstInit())) {
            g_irrst_ready = 1;
        }
    }
    return 1;
}

long StartPAD(void) {
    g_pad_started = 1;
    return 1;
}

void StopPAD(void) {
    g_pad_started = 0;
}

void ChangeClearPAD(long val) {
    (void)val;
}

/* Clean interactive 3DS bottom-screen HUD & touch control panel (40x30 console) */
static void draw_bottom_hud(void) {
    if (g_3ds_show_log) return;
    uint32_t fr = psx_gpu_frame_count();
    if (!g_hud_dirty && (fr - g_last_hud_frame) < 15) return;
    g_last_hud_frame = fr;
    g_hud_dirty = 0;

    printf("\x1b[2J\x1b[1;1H");
    printf("\x1b[36;1m========================================\x1b[0m\n");
    printf("\x1b[36;1m     MEGA MAN LEGENDS 3DS  (Native)     \x1b[0m\n");
    printf("\x1b[36;1m========================================\x1b[0m\n");
    printf(" Stage: %02u-%02u   Zenny: %-9ld  30fps\n",
           (unsigned)Game_work.stage_no, (unsigned)Game_work.area_no,
           (long)Game_work.money);
    printf(" Display: %s   Audio: 3DS NDSP\n\n",
           g_3ds_widescreen ? "\x1b[32;1m400x240 WIDE\x1b[0m" : "\x1b[33;1m320x240  4:3\x1b[0m");

    /* Row 1: y = 56..108 (console rows 8..13) */
    printf("  +----------------+  +----------------+\n");
    printf("  |                |  |                |\n");
    printf("  |  %s  |  |   MAP (SEL)    |\n",
           g_3ds_widescreen ? "\x1b[32;1m16:9  WIDE  \x1b[0m" : "\x1b[33;1m 4:3  ORIG  \x1b[0m");
    printf("  |  (Tap Toggle)  |  |  (Hold/Tap)    |\n");
    printf("  |                |  |                |\n");
    printf("  +----------------+  +----------------+\n\n");

    /* Row 2: y = 118..168 (console rows 15..20) */
    printf("  +----------------+  +----------------+\n");
    printf("  |                |  |                |\n");
    printf("  |   L2:  LOOK    |  |   R2: CENTER   |\n");
    printf("  |    (Hold)      |  |    (Hold)      |\n");
    printf("  |                |  |                |\n");
    printf("  +----------------+  +----------------+\n\n");

    /* Row 3: y = 178..228 (console rows 22..27) */
    printf("  +----------------+  +----------------+\n");
    printf("  |                |  |                |\n");
    printf("  |  MENU (START)  |  |   DEBUG LOG    |\n");
    printf("  |                |  |                |\n");
    printf("  +----------------+  +----------------+\n");
    printf("\x1b[37m Y:Buster X:SpWpn B:Jump A:Kick L/R:Cam\x1b[0m");
}

void psx_pad_poll(void) {
    hidScanInput();
    if (g_irrst_ready) irrstScanInput();

    u32 k = hidKeysHeld();
    u32 kdown = hidKeysDown();
    circlePosition cpad = {0, 0};
    circlePosition cstick = {0, 0};
    touchPosition touch = {0, 0};
    hidCircleRead(&cpad);
    if (g_irrst_ready) irrstCstickRead(&cstick);
    if (k & KEY_TOUCH) hidTouchRead(&touch);

    if (!g_pad_started || !g_pad_buf_a || g_pad_len_a < 4) return;

    if (g_autopress_mode < 0) {
        FILE *f3 = fopen("sdmc:/3ds/Legends3DSDecomp/autopress_playtest.flag", "rb");
        if (f3) {
            g_autopress_mode = 3;
            fclose(f3);
        } else {
            FILE *f2 = fopen("sdmc:/3ds/Legends3DSDecomp/autopress_newgame.flag", "rb");
            if (f2) {
                g_autopress_mode = 2;
                fclose(f2);
            } else {
                FILE *f1 = fopen("sdmc:/3ds/Legends3DSDecomp/autopress_title.flag", "rb");
                g_autopress_mode = f1 ? 1 : 0;
                if (f1) fclose(f1);
            }
        }
    }

    uint16_t psx = 0;
    if (k & KEY_SELECT) psx |= PAD_SELECT;
    if (k & KEY_START)  psx |= PAD_START;

    /* D-Pad + Circle Pad movement (deadzone 28) */
    if ((k & KEY_DUP)    || cpad.dy >  28) psx |= PAD_UP;
    if ((k & KEY_DDOWN)  || cpad.dy < -28) psx |= PAD_DOWN;
    if ((k & KEY_DRIGHT) || cpad.dx >  28) psx |= PAD_RIGHT;
    if ((k & KEY_DLEFT)  || cpad.dx < -28) psx |= PAD_LEFT;

    /* Shoulders + New 3DS C-Stick / Old 3DS Circle Pad Pro camera controls */
    if ((k & KEY_L)  || cstick.dx < -24) psx |= PAD_L1;
    if ((k & KEY_R)  || cstick.dx >  24) psx |= PAD_R1;
    if ((k & KEY_ZL) || cstick.dy >  36) psx |= PAD_L2;
    if ((k & KEY_ZR) || cstick.dy < -36) psx |= PAD_R2;

    if (k & KEY_X) psx |= PAD_TRIANGLE;
    if (k & KEY_A) psx |= PAD_CIRCLE;
    if (k & KEY_B) psx |= PAD_CROSS;
    if (k & KEY_Y) psx |= PAD_SQUARE;

    /* Bottom-screen touchscreen shortcuts */
    if (g_3ds_show_log) {
        /* Tap anywhere on bottom screen to return to HUD panel */
        if (kdown & KEY_TOUCH) {
            g_3ds_show_log = 0;
            g_hud_dirty = 1;
        }
    } else if (k & KEY_TOUCH) {
        int tx = touch.px, ty = touch.py;
        if (ty >= 54 && ty <= 112) {
            if (tx < 160) {
                if (kdown & KEY_TOUCH) {
                    g_3ds_widescreen = !g_3ds_widescreen;
                    g_hud_dirty = 1;
                }
            } else {
                psx |= PAD_SELECT;
            }
        } else if (ty >= 114 && ty <= 172) {
            if (tx < 160) psx |= PAD_L2;
            else          psx |= PAD_R2;
        } else if (ty >= 174 && ty <= 236) {
            if (tx < 160) {
                psx |= PAD_START;
            } else if (kdown & KEY_TOUCH) {
                g_3ds_show_log = 1;
                printf("\x1b[2J\x1b[1;1H=== DEBUG LOG (tap screen for HUD) ===\n");
            }
        }
    }

    draw_bottom_hud();

    /* Optional test-only auto-press: mode 1=title, mode 2=newgame, mode 3=full playtest (CONTINUE+ST00+Map+Menu) */
    if (g_autopress_mode == 3) {
        uint32_t fr = psx_gpu_frame_count();
        if (fr >= 155 && fr <= 165) psx |= PAD_START;       /* Skip ST01 clouds */
        else if (fr >= 265 && fr <= 272) psx |= PAD_START;  /* Press Start on Title */
        else if (fr >= 315 && fr <= 320) psx |= PAD_DOWN;   /* Move cursor to CONTINUE */
        else if (fr >= 335 && fr <= 340) psx |= PAD_CROSS;  /* Open CONTINUE Memory Card screen! */
        else if (fr >= 400 && fr <= 406) psx |= PAD_CIRCLE; /* Back out of CONTINUE */
        else if (fr >= 435 && fr <= 440) psx |= PAD_UP;     /* Move back to NEW GAME */
        else if (fr >= 455 && fr <= 460) psx |= PAD_CROSS;  /* Start NEW GAME */
        else if (fr >= 620 && fr <= 626) psx |= PAD_START;  /* Skip ST00_00 intro cutscene */
        else if ((fr >= 760 && fr <= 765) || (fr >= 795 && fr <= 800)) psx |= PAD_CROSS;
        else if (fr >= 815 && fr <= 900) {                  /* Run down hallway + fire Buster! */
            psx |= PAD_UP;
            if ((fr >= 835 && fr <= 840) || (fr >= 865 && fr <= 870)) psx |= PAD_SQUARE;
        }
        else if (fr >= 920 && fr <= 926) psx |= PAD_CROSS;  /* Dismiss Roll's "Wait a second!" */
        else if (fr >= 945 && fr <= 950) psx |= PAD_SELECT; /* Open Dungeon Map! */
        else if (fr >= 995 && fr <= 1000) psx |= PAD_SELECT;/* Close Map */
        else if (fr >= 1020 && fr <= 1025) psx |= PAD_START;/* Open Pause / Equipment Subscreen! */
    } else if (g_autopress_mode >= 1) {
        uint32_t fr = psx_gpu_frame_count();
        if (fr >= 155 && fr <= 165) {
            psx |= PAD_START;
        }
        if (g_autopress_mode >= 2) {
            if (fr >= 265 && fr <= 272) {
                psx |= PAD_START;
            } else if (fr >= 325 && fr <= 332) {
                psx |= PAD_CROSS;
            } else if (fr >= 490 && fr <= 496) {
                psx |= PAD_START;
            } else if ((fr >= 640 && fr <= 645) || (fr >= 680 && fr <= 685) || (fr >= 715 && fr <= 720)) {
                psx |= PAD_CROSS;
            } else if (fr >= 740 && fr <= 790) {
                psx |= PAD_UP;
                if (fr >= 760 && fr <= 764) psx |= PAD_SQUARE;
            }
        }
    }

    uint16_t raw = (uint16_t)(~psx);
    g_pad_buf_a[0] = 0x00;
    g_pad_buf_a[1] = 0x41;
    g_pad_buf_a[2] = (uint8_t)(raw & 0xFF);
    g_pad_buf_a[3] = (uint8_t)(raw >> 8);
}
