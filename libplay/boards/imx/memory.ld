/* RT1062 Play-family physical RAM. Applications choose their own sections
 * and SEMC pool partitions. APP_ORIGIN/APP_FLASH_LENGTH come from the
 * selected board's firmware image contract. */
LIBPLAY_IMX_ITCM_ORIGIN = 0x00000000;
/* RT1062 has 512 KiB total FlexRAM. Reset_Handler assigns four banks to
 * ITCM, eight to DTCM and four to OCRAM (32 KiB per bank). The separate
 * fixed 512 KiB OCRAM window starts at 0x20200000. */
LIBPLAY_IMX_ITCM_LENGTH = 128K;
LIBPLAY_IMX_DTCM_ORIGIN = 0x20000000;
LIBPLAY_IMX_DTCM_LENGTH = 256K;
LIBPLAY_IMX_OCRAM_ORIGIN = 0x20200000;
LIBPLAY_IMX_OCRAM_LENGTH = 512K;
LIBPLAY_IMX_SEMC_ORIGIN = 0x80000000;
LIBPLAY_IMX_SEMC_LENGTH = 32M;
