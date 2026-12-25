#include <3ds.h>
#include "psx_mem.h"
#include "psyq/libapi.h"
#include "pad.h"
#include <stdio.h>
#include <string.h>

static uint8_t *g_pad_buf_a = NULL;
static long g_pad_len_a = 0;
static uint8_t *g_pad_buf_b = NULL;
static long g_pad_len_b = 0;
static int g_pad_started = 0;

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

extern uint32_t psx_gpu_frame_count(void);
static int g_autopress_mode = -1; /* 0=off, 1=title, 2=newgame */

void psx_pad_poll(void) {
    hidScanInput();
    u32 k = hidKeysHeld();
    if (!g_pad_started || !g_pad_buf_a || g_pad_len_a < 4) return;

    if (g_autopress_mode < 0) {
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

    uint16_t psx = 0;
    if (k & KEY_SELECT) psx |= PAD_SELECT;
    if (k & KEY_START)  psx |= PAD_START;
    if (k & (KEY_DUP | KEY_CPAD_UP))       psx |= PAD_UP;
    if (k & (KEY_DRIGHT | KEY_CPAD_RIGHT)) psx |= PAD_RIGHT;
    if (k & (KEY_DDOWN | KEY_CPAD_DOWN))   psx |= PAD_DOWN;
    if (k & (KEY_DLEFT | KEY_CPAD_LEFT))   psx |= PAD_LEFT;
    if (k & KEY_L)      psx |= PAD_L1;
    if (k & KEY_R)      psx |= PAD_R1;
    if (k & KEY_ZL)     psx |= PAD_L2;
    if (k & KEY_ZR)     psx |= PAD_R2;
    if (k & KEY_X)      psx |= PAD_TRIANGLE;
    if (k & KEY_A)      psx |= PAD_CIRCLE;
    if (k & KEY_B)      psx |= PAD_CROSS;
    if (k & KEY_Y)      psx |= PAD_SQUARE;

    /* Optional test-only auto-press: mode 1 skips ST01->Title; mode 2 also picks New Game->ST00 */
    if (g_autopress_mode >= 1) {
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
