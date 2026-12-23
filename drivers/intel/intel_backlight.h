#ifndef INTEL_BACKLIGHT_H
#define INTEL_BACKLIGHT_H

#include "../pci/pci.h"

/*
 * Initialize the Intel backlight driver.
 *
 * This initial implementation is read-only.
 *
 * Returns:
 *  0 on successful initialization.
 * -1 on failure.
 */
int intel_backlight_init(const pci_device_t *device);

#endif
