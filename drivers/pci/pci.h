#ifndef PCI_H
#define PCI_H

#include <stdint.h>

#define PCI_CONFIG_ADDRESS 0xCF8
#define PCI_CONFIG_DATA    0xCFC

#define PCI_MAX_BUSES      256u
#define PCI_MAX_DEVICES    32u
#define PCI_MAX_FUNCTIONS  8u

#define PCI_BAR_COUNT      6u

typedef struct {
    uint8_t bus;
    uint8_t device;
    uint8_t function;

    uint16_t vendor_id;
    uint16_t device_id;

    uint8_t header_type;

} pci_device_t;

typedef struct {
    uint64_t base;

    uint8_t is_io;
    uint8_t is_64bit;
    uint8_t prefetchable;

} pci_bar_t;

/*
 * Read one 32-bit PCI configuration register.
 *
 * Returns 0 on success, -1 on invalid arguments.
 */
int pci_read_config32(uint8_t bus,uint8_t device,uint8_t function,uint8_t offset,uint32_t *value);

/*
 * Find a PCI device by vendor and device ID.
 *
 * Returns 0 when found, -1 when not found or on error.
 */
int pci_find_device(uint16_t vendor_id,uint16_t device_id,pci_device_t *result);

/*
 * Decode a PCI Base Address Register.
 *
 * Returns 0 on success, -1 on invalid or unsupported BAR.
 */
int pci_read_bar(const pci_device_t *device,uint8_t bar_index,pci_bar_t *bar);

#endif
