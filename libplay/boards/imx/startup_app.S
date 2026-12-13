/* SPDX-License-Identifier: MIT */
/* Cortex-M7 application entry for the Play RT/Play+ memory contract. board_memory_init
 * must return zero only after both SEMC banks are accessible. */
.syntax unified
.cpu cortex-m7
.thumb

.section .isr_vector,"ax",%progbits
.balign 1024
.global board_vectors
board_vectors:
    .word _stack_top
    .word Reset_Handler
    .rept 13
    .word Default_Handler
    .endr
    .word SysTick_Handler
    /* IRQ 0..175 covers the RT1062's named sources through IRQ 173. The
     * SDK currently uses only through IRQ 122. Keep reset code inside the
     * stock application's first 1 KiB instead of reserving 240 IRQs. */
    .rept 176
    .word Default_Handler
    .endr
#ifdef LIBPLAY_BOARD_RT
    /* Match the stock Play RT reset entry at application offset 0x32c.
     * All 176 IRQ vectors remain present; this gap is unused by our reset. */
    .space 0x2c, 0
#endif

#if defined(LIBPLAY_BOARD_RT)
/* Keep the handler in the vector output section so the linker cannot round
 * its 0x32c entry up to a 16-byte .text input alignment. */
.section .isr_vector,"ax",%progbits
#else
.section .text.Reset_Handler,"ax",%progbits
#endif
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

    /* Polyend's RT reset entry disables the inherited WDOG1, WDOG2 and
     * RTWDOG before initializing data. Do the same before SEMC bring-up;
     * the bootloader may jump here without a full chip reset. */
    bl disable_inherited_watchdogs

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
    /* Apps without the optional OCRAM section resolve both bounds to
     * zero, so copy_words returns before accessing memory. */
    .weak __wt_data_load, __wt_data_start, __wt_data_end
    ldr r0, =__wt_data_load
    ldr r1, =__wt_data_start
    ldr r2, =__wt_data_end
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
#if defined(LIBPLAY_IMX_ICACHE_ONLY)
    bl hal_cache_imx_enable_icache_only
#elif defined(LIBPLAY_IMX_SDRAM_CACHE)
    /* SDRAM and DMA buffers are initialized; enable the opt-in cache policy
     * before USB, SAI or LED DMA is started by hal_init and main. */
    bl hal_cache_imx_enable
#endif
#ifdef LIBPLAY_BOOT_PAD_MARKER
    movs r0, #2
    bl hal_boot_pad_marker_imx
    movs r0, #3
    bl hal_boot_pad_marker_imx
#endif
    bl hal_init
#ifdef LIBPLAY_BOOT_PAD_MARKER
    movs r0, #11
    bl hal_boot_pad_marker_imx
#endif
    bl main
1:  b 1b
.size Reset_Handler, .-Reset_Handler

.type disable_inherited_watchdogs,%function
.thumb_func
disable_inherited_watchdogs:
    /* WDOG1/2 WMCR.PDE (bit 0) and WCR.WDE (bit 2). */
    ldr r0, =0x400b8000
    ldrh r1, [r0, #8]
    bic r1, r1, #1
    strh r1, [r0, #8]
    ldrh r1, [r0]
    bic r1, r1, #4
    strh r1, [r0]
    ldr r0, =0x400d0000
    ldrh r1, [r0, #8]
    bic r1, r1, #1
    strh r1, [r0, #8]
    ldrh r1, [r0]
    bic r1, r1, #4
    strh r1, [r0]

    /* RTWDOG CMD32EN selects a 32-bit or two-word unlock sequence. */
    ldr r0, =0x400bc000
    ldr r1, [r0]
    tst r1, #0x2000
    beq 1f
    ldr r2, =0xd928c520
    str r2, [r0, #4]
    b 2f
1:  ldr r2, =0xc520
    str r2, [r0, #4]
    ldr r2, =0xd928
    str r2, [r0, #4]
2:  ldr r2, =0xffff
    str r2, [r0, #8]
    ldr r1, [r0]
    bic r1, r1, #0x80
    orr r1, r1, #0x20
    str r1, [r0]

    /* The bootloader may have left SysTick counting. */
    ldr r0, =0xe000e010
    ldr r1, [r0]
    bic r1, r1, #1
    str r1, [r0]
    bx lr
.size disable_inherited_watchdogs, .-disable_inherited_watchdogs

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
