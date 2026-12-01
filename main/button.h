#pragma once

/**
 * BOOT button handling:
 *   hold >= 3 s  -> recovery access point for 10 minutes
 *   hold >= 10 s -> factory reset
 */
void button_init(void);
