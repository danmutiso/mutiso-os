#ifndef INTEL_BACKLIGHT_H
#define INTEL_BACKLIGHT_H

#include <stdint.h>
#include "../pci/pci.h"

/*
 * Initialize the Intel backlight driver.
 *
 * Returns:
 *  0 on success.
 * -1 on failure.
 */
int intel_backlight_init(const pci_device_t *device);

/*
 * Set display brightness.
 *
 * Valid range: 1–100 percent.
 * Zero is deliberately excluded to avoid accidentally
 * turning the display completely off.
 *
 * Returns:
 *  0 on success.
 * -1 on failure.
 */
int intel_backlight_set_brightness(uint32_t percentage);

/*
 * Read the current PWM duty percentage.
 *
 * Returns:
 *  0 on success.
 * -1 on failure.
 */
int intel_backlight_get_brightness(uint32_t *percentage);

#endif
