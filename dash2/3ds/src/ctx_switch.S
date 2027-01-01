/* Cooperative ARM32 fiber switch for PS1 OpenTh / ChangeTh / CloseTh.
 *
 * void psx_ctx_switch(uint32_t **old_sp_out, uint32_t *new_sp);
 *
 * AAPCS-VFP compliant: saves both GPR callee-saved registers ({r3-r11, lr} = 40 B,
 * keeping 8-byte stack alignment) and VFPv2 callee-saved registers ({d8-d15} = 64 B),
 * stores sp into *old_sp_out, switches sp to new_sp, and restores them.
 */
    .syntax unified
    .arch armv6k
    .fpu vfpv2
    .arm
    .align 2
    .global psx_ctx_switch
    .type psx_ctx_switch, %function
psx_ctx_switch:
    push    {r3-r11, lr}
    vpush   {d8-d15}
    str     sp, [r0]
    mov     sp, r1
    vpop    {d8-d15}
    pop     {r3-r11, pc}
    .size psx_ctx_switch, .-psx_ctx_switch
