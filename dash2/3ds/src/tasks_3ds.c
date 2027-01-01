/* Cooperative PS1 BIOS tasks for Nintendo 3DS using zero-overhead ARM32 fibers.
 * Replaces desktop SDL3 threads (1 MB each) with 5 aligned 32 KB fiber stacks (160 KB total).
 */
#include "main_thread_initialization.h"

#include <stdint.h>
#include <string.h>

extern void psx_ctx_switch(uint32_t **old_sp_out, uint32_t *new_sp);

enum {
    THREAD_COUNT = MAIN_THREAD_COUNT + 1,
    FIBER_STACK_BYTES = 32768
};

typedef struct Fiber {
    int open;
    long (*entry)(void);
    uint32_t *sp;
} Fiber;

static Fiber g_fibers[THREAD_COUNT];
static uint8_t g_fiber_stacks[MAIN_THREAD_COUNT][FIBER_STACK_BYTES] __attribute__((aligned(16)));
static unsigned g_current = 0;

static unsigned number_of(uint32_t handle)
{
    return handle - MAIN_THREAD_HANDLE;
}

static void fiber_trampoline(void)
{
    Fiber *f = &g_fibers[g_current];
    if (f->entry) {
        f->entry();
    }
    f->open = 0;
    for (;;) {
        ChangeTh(MAIN_THREAD_HANDLE);
    }
}

static void fiber_init_stack(unsigned slot)
{
    uint8_t *top = g_fiber_stacks[slot - 1] + FIBER_STACK_BYTES;
    top = (uint8_t *)((uintptr_t)top & ~7u);
    /* Initial frame matching psx_ctx_switch pop order:
     * vpop {d8-d15} (16 words = 64 bytes)
     * pop  {r3-r11, pc} (10 words = 40 bytes) */
    uint32_t *sp = (uint32_t *)top - 26;
    memset(sp, 0, 26 * sizeof(uint32_t));
    sp[25] = (uint32_t)(uintptr_t)fiber_trampoline;
    g_fibers[slot].sp = sp;
}

extern void elysium_logf(const char *fmt, ...);

long OpenTh(long (*function)(void), unsigned long stackPointer, unsigned long globalPointer)
{
    unsigned slot = 1;
    (void)stackPointer;
    (void)globalPointer;
    g_fibers[0].open = 1;
    while (slot < THREAD_COUNT && g_fibers[slot].open) {
        slot++;
    }
    if (slot == THREAD_COUNT) {
        elysium_logf("ERR: OpenTh out of slots!");
        return -1;
    }
    g_fibers[slot].open = 1;
    g_fibers[slot].entry = function;
    fiber_init_stack(slot);
    elysium_logf("OpenTh -> slot=%u fn=%p", slot, (void *)function);
    return (long)(MAIN_THREAD_HANDLE + slot);
}

int CloseTh(long handle)
{
    const unsigned slot = number_of((uint32_t)handle);
    if (slot > 0 && slot < THREAD_COUNT) {
        g_fibers[slot].open = 0;
    }
    return 1;
}

int ChangeTh(long handle)
{
    const unsigned next = number_of((uint32_t)handle);
    unsigned prev;
    if (next >= THREAD_COUNT || next == g_current) {
        return 1;
    }
    prev = g_current;
    g_current = next;
    psx_ctx_switch(&g_fibers[prev].sp, g_fibers[next].sp);
    return 1;
}

void InitializeTaskStackArena(void)
{
    int i;
    g_current = 0;
    memset(g_fibers, 0, sizeof(g_fibers));
    g_fibers[0].open = 1;
    for (i = 0; i < MAIN_THREAD_COUNT; i++) {
        g_cooperativeTasks[i].flags = 0;
        g_cooperativeTasks[i].stopCallbacks = 0;
    }
    g_currentTask = g_cooperativeTasks;
}

void SwitchToFastMemoryStack(void) {}
void RestoreStack(void) {}
void InitializeExceptionHandler(void) {}

int EnterGameCriticalSection(void) { return 0; }
void ExitCriticalSection(void) {}

long StopRCnt(unsigned long counter) { (void)counter; return 1; }
long DisableEvent(long event) { (void)event; return 1; }
