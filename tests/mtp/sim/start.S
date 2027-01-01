    .section .text.start,"ax"
    .global _start
_start:
    mov.l stack_addr,r15
    mov.l bss_addr,r1
    mov.l bss_end,r2
    mov #0,r3
clear_loop:
    cmp/hs r2,r1
    bt cleared
    mov.l r3,@r1
    add #4,r1
    bra clear_loop
    nop
cleared:
    mov #0,r4
    mov #0,r5
    mov.l c_main,r0
    jsr @r0
    nop
    mov r0,r5
    mov #1,r4
    trapa #34
    nop
    .align 2
stack_addr: .long 0x70000
bss_addr:   .long __bss_start
bss_end:    .long __bss_end
c_main:     .long run_tests

    .section .note.GNU-stack,"",@progbits

    .text
    .align 2
    .global sim_fail
sim_fail:
    mov r4,r5
    mov #1,r0
    or r0,r5
    mov #1,r4
    trapa #34
    nop
