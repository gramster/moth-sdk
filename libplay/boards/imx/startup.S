/* SPDX-License-Identifier: MIT */
/* Minimal Cortex-M7 application entry for Play RT and Play+ boot probes. */
.syntax unified
.cpu cortex-m7
.thumb

.section .isr_vector,"a",%progbits
.balign 1024
.global board_vectors
board_vectors:
    .word _stack_top
    .word Reset_Handler
    .rept 13
    .word Default_Handler
    .endr
    .word SysTick_Handler
    .rept 240
    .word Default_Handler
    .endr

.section .text.Reset_Handler,"ax",%progbits
.global Reset_Handler
.type Reset_Handler,%function
.thumb_func
Reset_Handler:
    cpsid i
    /* Match the production app's 128K ITCM / 256K DTCM / 128K OCRAM
     * FlexRAM split before copying data or using the stack. */
    ldr r0, =0x400ac044
    ldr r1, =0xaaaaff55
    str r1, [r0]
    ldr r0, =0x400ac040
    ldr r1, [r0]
    orr r1, r1, #4
    str r1, [r0]
    dsb
    isb
    ldr r0, =_stack_top
    msr msp, r0
    ldr r0, =0xe000ed08
    ldr r1, =board_vectors
    str r1, [r0]
    /* Mirror production startup: hard-float SDK probes may use CP10/CP11. */
    ldr r0, =0xe000ed88
    ldr r1, [r0]
    ldr r2, =0x00f00000
    orrs r1, r2
    str r1, [r0]
    dsb
    isb
    ldr r0, =_sidata
    ldr r1, =_sdata
    ldr r2, =_edata
1:
    cmp r1, r2
    bcs 2f
    ldr r3, [r0], #4
    str r3, [r1], #4
    b 1b
2:
    ldr r1, =_sbss
    ldr r2, =_ebss
    movs r3, #0
3:
    cmp r1, r2
    bcs 4f
    str r3, [r1], #4
    b 3b
4:
    cpsie i
    bl main
5:
    b 5b
.size Reset_Handler, .-Reset_Handler

.section .text.Default_Handler,"ax",%progbits
.global Default_Handler
.type Default_Handler,%function
.thumb_func
Default_Handler:
    b Default_Handler
.weak SysTick_Handler
.thumb_set SysTick_Handler, Default_Handler
