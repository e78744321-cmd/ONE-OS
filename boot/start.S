.section .text.boot
.global _start

_start:
    // Mask interrupts
    msr daifset, #0xf

    // Set up the kernel stack
    ldr x0, =__stack_top
    mov sp, x0

    // Clear BSS
    ldr x0, =__bss_start
    ldr x1, =__bss_end

clear_bss:
    cmp x0, x1
    b.hs bss_done
    str xzr, [x0], #8
    b clear_bss

bss_done:
    bl kernel_main

halt:
    wfe
    b halt

.section .bss.stack, "aw", %nobits
.align 12
stack_bottom:
    .skip 16384
.global __stack_top
__stack_top:
