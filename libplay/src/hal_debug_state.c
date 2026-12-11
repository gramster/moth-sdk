/* Shared application diagnostic state. Each board's USB transport may expose
 * these fields, but the state exists independently of that transport. */
#include "hal_debug.h"
#include "play_hal.h"

volatile uint8_t hal_debug_stage;
volatile uint8_t hal_debug_sub;
volatile uint32_t hal_debug_input[8];
volatile uint32_t hal_debug_extra[4];
volatile uint32_t hal_debug_misc[4];
uint32_t hal_build_id;
