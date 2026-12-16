/*
 * NXP SE050C2 EdgeLock secure element on the shared I2C bus (0x48).
 *
 * GPIO8 is the active-high enable — it must be HIGH before any I2C
 * transaction, and the chip needs a short wake delay after enabling.
 *
 * This boilerplate only powers it up and probes the bus. The SE050
 * speaks T=1 over I2C; for real key storage / crypto, drop in NXP's
 * Plug & Trust middleware (SE05x SDK) on top of i2c_bus, or port the
 * factory test kit's soft-reset + ATR link check.
 */
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Drive SE_EN high and probe 0x48. Returns true if the SE answers. */
bool se050_init(void);

/* Enable/disable the chip (e.g. to save power when unused). */
void se050_set_enabled(bool enabled);

#ifdef __cplusplus
}
#endif