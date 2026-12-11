/* MK66 Play FTFE application replacement. This is board-specific code. */
#include "hal_flash_k66.h"
#include "mk66_regs.h"

/* MK66F18 FTFE + FMC registers.
 * Note: mk66_regs.h lists FTFE_FCCOB0..11 in ascending offset order, but on
 * Kinetis silicon the FCCOB bytes are big-endian within each 32-bit word:
 *   0x40020004 = FCCOB3 (addr[7:0])  .. 0x40020007 = FCCOB0 (cmd)
 *   0x40020008 = FCCOB7 (data[0])    .. 0x4002000B = FCCOB4 (data[3])
 *   0x4002000C = FCCOBB (data[4])    .. 0x4002000F = FCCOB8 (data[7])
 * Writing 32-bit words directly matches little-endian ARM layout cleanly. */
#define HAL_FLASH_FTFE_FSTAT   (*(volatile uint8_t  *)0x40020000u)
#define HAL_FLASH_FTFE_FCCOB03 (*(volatile uint32_t *)0x40020004u)
#define HAL_FLASH_FTFE_FCCOB47 (*(volatile uint32_t *)0x40020008u)
#define HAL_FLASH_FTFE_FCCOB8B (*(volatile uint32_t *)0x4002000Cu)
#define HAL_FLASH_FMC_PFB01CR  (*(volatile uint32_t *)0x4001F004u)
#define HAL_FLASH_SYST_CSR     (*(volatile uint32_t *)0xE000E010u)
#define HAL_FLASH_DMA_CERQ     (*(volatile uint8_t  *)0x40008019u)

/* Runs strictly from SRAM_L (.ramfunc) with all interrupts and DMA stopped.
 * Calls ZERO functions in flash (no libc, no helpers). */
__attribute__((section(".ramfunc"), noinline, noreturn))
void hal_flash_k66_replace_and_reboot(const uint32_t *src32)
{
    uint32_t pass, addr, off;
    volatile uint32_t d;

    __asm volatile ("cpsid i" ::: "memory");

    /* Stop SysTick and all eDMA channels so nothing touches flash or SDRAM. */
    HAL_FLASH_SYST_CSR = 0u;
    HAL_FLASH_DMA_CERQ = 0x40u;                         /* CAER: clear all requests */
    for (d = 0u; d < 4000u; d++) { }

    /* Refresh watchdog in case it was armed. */
    WDOG->WDOG_REFRESH = 0xA602u;
    WDOG->WDOG_REFRESH = 0xB480u;

    /* MK66F18 requires RUN mode (<=120 MHz) for FTFE erase/program; HSRUN
     * (180 MHz) forbids flash programming.  Step dividers down to 90 MHz core /
     * 60 MHz bus / 60 MHz FlexBus / 22.5 MHz flash before leaving HSRUN. */
    SIM->SIM_CLKDIV1 = 0x12270000u;
    __asm volatile ("dsb\n isb\n" ::: "memory");
    for (d = 0u; d < 2000u; d++) { }

    SMC->SMC_PMCTRL = 0x00u;                     /* RUN mode */
    while (SMC->SMC_PMSTAT != 0x01u) { }

    /* Disable and invalidate LMEM program-flash cache and FMC prefetch/cache. */
    LMEM->LMEM_PCCCR = 0x85000000u;              /* GO | INVW1 | INVW0, ENC=0 */
    while (LMEM->LMEM_PCCCR & 0x80000000u) { }
    HAL_FLASH_FMC_PFB01CR = (HAL_FLASH_FMC_PFB01CR & ~0x0000001Fu) | 0x00F00000u;
    __asm volatile ("dsb\n isb\n" ::: "memory");

    /* Flash sectors 0x00001000..0x000B0000 first (pass 0), then Sector 0
     * (0x00000000) last (pass 1) so the 0x400..0x40F FCFG erased window is
     * kept to ~15 ms. */
    for (pass = 0u; pass < 2u; pass++) {
        uint32_t start = (pass == 0u) ? HAL_FLASH_SECTOR_SIZE : 0u;
        uint32_t end   = (pass == 0u) ? HAL_FLASH_APP_WINDOW  : HAL_FLASH_SECTOR_SIZE;

        for (addr = start; addr < end; addr += HAL_FLASH_SECTOR_SIZE) {
            /* Keep watchdog fed on every 4 KiB sector. */
            WDOG->WDOG_REFRESH = 0xA602u;
            WDOG->WDOG_REFRESH = 0xB480u;

            /* 1. Erase 4 KiB sector (FTFE cmd 0x09). */
            while (!(HAL_FLASH_FTFE_FSTAT & 0x80u)) { }
            HAL_FLASH_FTFE_FSTAT = 0x70u;               /* clear RDCOLERR/ACCERR/FPVIOL */
            HAL_FLASH_FTFE_FCCOB03 = (0x09u << 24) | (addr & 0x00FFFFFFu);
            HAL_FLASH_FTFE_FSTAT = 0x80u;               /* launch */
            while (!(HAL_FLASH_FTFE_FSTAT & 0x80u)) { }
            if (HAL_FLASH_FTFE_FSTAT & 0x71u) {
                /* Erase failed: reset so bootloader takes over safely. */
                SystemControl->SCB_AIRCR = 0x05FA0004u;
                for (;;) { }
            }

            /* 2. Program 8-byte phrases (FTFE cmd 0x07), skipping all-0xFF. */
            for (off = 0u; off < HAL_FLASH_SECTOR_SIZE; off += 8u) {
                uint32_t idx = (addr + off) >> 2;
                uint32_t w0 = src32[idx];
                uint32_t w1 = src32[idx + 1u];

                if (w0 == 0xFFFFFFFFu && w1 == 0xFFFFFFFFu) continue;

                while (!(HAL_FLASH_FTFE_FSTAT & 0x80u)) { }
                HAL_FLASH_FTFE_FSTAT = 0x70u;
                HAL_FLASH_FTFE_FCCOB03 = (0x07u << 24) | ((addr + off) & 0x00FFFFFFu);
                HAL_FLASH_FTFE_FCCOB47 = w0;
                HAL_FLASH_FTFE_FCCOB8B = w1;
                HAL_FLASH_FTFE_FSTAT = 0x80u;
                while (!(HAL_FLASH_FTFE_FSTAT & 0x80u)) { }
                if (HAL_FLASH_FTFE_FSTAT & 0x71u) {
                    SystemControl->SCB_AIRCR = 0x05FA0004u;
                    for (;;) { }
                }
            }
        }
    }

    /* Invalidate FMC cache and trigger full MCU reset into the new firmware. */
    HAL_FLASH_FMC_PFB01CR |= 0x00F00000u;
    __asm volatile ("dsb\n isb\n" ::: "memory");
    SystemControl->SCB_AIRCR = 0x05FA0004u;
    for (;;) { }
}

