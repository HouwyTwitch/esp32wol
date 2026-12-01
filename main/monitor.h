#pragma once

#include <stdint.h>

/** Background online checks of the saved devices. */
void monitor_init(void);
/** The web UI is open: poll more often for a while. */
void monitor_touch(void);
