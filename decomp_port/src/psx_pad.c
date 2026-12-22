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
static int g_autopress_start = -1;

void psx_pad_poll(void) {
    hidScanInput();
    u32 k = hidKeysHeld();
    if (!g_pad_started || !g_pad_buf_a || g_pad_len_a < 4) return;

    if (g_autopress_start < 0) {
        FILE *f = fopen("sdmc:/3ds/Legends3DSDecomp/autopress_title.flag", "rb");
        g_autopress_start = f ? 1 : 0;
        if (f) fclose(f);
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

    /* Optional test-only auto-press to skip ST01 intro into Title Screen */
    if (g_autopress_start == 1) {
        uint32_t fr = psx_gpu_frame_count();
        if (fr >= 155 && fr <= 165) {
            psx |= PAD_START;
        }
    }

    uint16_t raw = (uint16_t)(~psx);
    g_pad_buf_a[0] = 0x00;
    g_pad_buf_a[1] = 0x41;
    g_pad_buf_a[2] = (uint8_t)(raw & 0xFF);
    g_pad_buf_a[3] = (uint8_t)(raw >> 8);
}
