/* Cooperative ARM32 fiber switch for PS1 OpenTh / ChangeTh / CloseTh.
 *
 * void psx_ctx_switch(uint32_t **old_sp_out, uint32_t *new_sp);
 *
 * Saves callee-saved registers (r4-r11, lr) onto the current stack, stores the
 * resulting sp into *old_sp_out, switches sp to new_sp, and pops {r4-r11, pc}.
 */
    .syntax unified
    .arch armv6k
    .arm
    .align 2
    .global psx_ctx_switch
    .type psx_ctx_switch, %function
psx_ctx_switch:
    push    {r4-r11, lr}
    str     sp, [r0]
    mov     sp, r1
    pop     {r4-r11, pc}
    .size psx_ctx_switch, .-psx_ctx_switch
