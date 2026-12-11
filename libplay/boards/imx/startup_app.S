/* SPDX-License-Identifier: MIT */
/* Cortex-M7 application entry for the Play RT/Play+ memory contract. board_memory_init
 * must return zero only after both SEMC banks are accessible. */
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
    /* Configure the 16 x 32 KiB FlexRAM banks before the first stack or
     * ITCM access. This application executes from FlexSPI during startup.
     * 0xAAAAFF55: 128 KiB OCRAM, 128 KiB ITCM, 256 KiB DTCM. RT1062 also
     * has a separate 512 KiB OCRAM block. */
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
    /* Enable CP10/CP11 before any hard-float C code. */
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
    bl copy_words
    ldr r0, =_sbss
    ldr r1, =_ebss
    bl zero_words

    ldr r0, =__ramfunc_load
    ldr r1, =__ramfunc_start
    ldr r2, =__ramfunc_end
    bl copy_words
    ldr r0, =__ramfunc_hi_load
    ldr r1, =__ramfunc_hi_start
    ldr r2, =__ramfunc_hi_end
    bl copy_words
    dsb
    isb

    bl board_memory_init
    cbz r0, 1f
    ldr r1, =0x20000030
    str r0, [r1] /* startup failure marker in reserved DTCM mailbox */
0:  b 0b
1:
    ldr r0, =_ssdram_bss
    ldr r1, =_esdram_bss
    bl zero_words
    bl hal_init
    bl main
1:  b 1b
.size Reset_Handler, .-Reset_Handler

.type copy_words,%function
.thumb_func
copy_words:
    cmp r1, r2
    bcs 2f
1:  ldr r3, [r0], #4
    str r3, [r1], #4
    cmp r1, r2
    bcc 1b
2:  bx lr
.size copy_words, .-copy_words

.type zero_words,%function
.thumb_func
zero_words:
    movs r2, #0
    cmp r0, r1
    bcs 2f
1:  str r2, [r0], #4
    cmp r0, r1
    bcc 1b
2:  bx lr
.size zero_words, .-zero_words

.section .text.Default_Handler,"ax",%progbits
.global Default_Handler
.type Default_Handler,%function
.thumb_func
Default_Handler:
    b Default_Handler
.weak SysTick_Handler
.thumb_set SysTick_Handler, Default_Handler
