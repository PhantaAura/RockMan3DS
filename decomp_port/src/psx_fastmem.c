#include "psx_mem.h"
#include "fastmem.h"
#include "vram.h"
#include <string.h>

void Mem_copy4(void *src, void *dst, sint32 words) {
    if (words <= 0) return;
    memcpy(dst, src, (size_t)words * 4u);
}

void Mem_copy16(void *src, void *dst, sint32 blocks) {
    if (blocks <= 0) return;
    memcpy(dst, src, (size_t)blocks * 16u);
}

void Mem_copy32(void *src, void *dst, sint32 blocks) {
    if (blocks <= 0) return;
    memcpy(dst, src, (size_t)blocks * 32u);
}

void Mem_clear(void *start, void *last) {
    uintptr_t a = (uintptr_t)start;
    uintptr_t b = (uintptr_t)last;
    if (b < a) return;
    /* Zeroes 32-bit words from start up to and including last (inclusive) */
    size_t bytes = (size_t)(b - a) + 4u;
    memset(start, 0, bytes);
}

void func_80017734(void) {
    uint32_t dirty = Clut_buf_dirty;
    if (!dirty) return;
    for (int row = 0; row < CLUT_BUF_ROWS; row++) {
        if (dirty & (1u << row)) {
            memcpy(&Clut_buf[CLUT_BUF_COPY + row * CLUT_BUF_COLS],
                   &Clut_buf[row * CLUT_BUF_COLS],
                   CLUT_BUF_COLS * sizeof(uint16_t));
        }
    }
    Clut_buf_dirty = 0;
}

void func_8001782C(uint32 *mask, uint32 *dst) {
    for (int i = 0; i < 0x40; i++) {
        dst[i] &= ~mask[i];
    }
}

void Stack_to_scratch(void) {}
void Stack_restore(void) {}

/* Overlay / shell entry points called from ROCK_NEO.EXE (Milestone 1 stubs) */
#define STUB_ONCE(name) \
    do { static int logged = 0; if (!logged) { logged = 1; psx_logf("STUB called: " #name); } } while (0)

void func_80101D94(void) { STUB_ONCE(func_80101D94); }
void func_801D8130(void) { STUB_ONCE(func_801D8130); }
int  func_801D816C(void) { STUB_ONCE(func_801D816C); return 0; }
