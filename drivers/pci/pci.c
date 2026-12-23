#include <stdint.h>

#include "pci.h"

#include "../port.h"
#include "../../memory/cpu.h"

/*
 * Construct the address used by PCI Configuration
 * Mechanism #1.
 */
static uint32_t pci_make_address(uint8_t bus,uint8_t device,uint8_t function,uint8_t offset) {

    return 0x80000000u
         | ((uint32_t)bus << 16)
         | ((uint32_t)device << 11)
         | ((uint32_t)function << 8)
         | ((uint32_t)offset & 0xFCu);
}

/*
 * Read one configuration dword.
 *
 * The address-port and data-port accesses must remain
 * one uninterrupted transaction.
 */
int pci_read_config32(uint8_t bus,uint8_t device,uint8_t function,uint8_t offset,uint32_t *value) {

    if (value == 0) {
        return -1;
    }

    if (device >= PCI_MAX_DEVICES ||
        function >= PCI_MAX_FUNCTIONS ||
        offset > 0xFC ||
        (offset & 0x03u)) {
        return -1;
    }

    uint32_t interrupt_state =
        cpu_save_interrupt_state();

    uint32_t address = pci_make_address(
        bus,
        device,
        function,
        offset
    );

    outl(PCI_CONFIG_ADDRESS, address);

    *value = inl(PCI_CONFIG_DATA);

    cpu_restore_interrupt_state(interrupt_state);

    return 0;
}

/*
 * Read vendor and device IDs from configuration
 * register zero.
 */
static int pci_read_identity(uint8_t bus,uint8_t device,uint8_t function,uint16_t *vendor_id,uint16_t *device_id) {

    uint32_t identity;

    if (pci_read_config32(
            bus,
            device,
            function,
            0x00,
            &identity
        ) != 0) {
        return -1;
    }

    *vendor_id = (uint16_t)(identity & 0xFFFFu);
    *device_id = (uint16_t)(identity >> 16);

    /*
     * Vendor ID 0xFFFF indicates an absent function.
     */
    if (*vendor_id == 0xFFFFu) {
        return -1;
    }

    return 0;
}

/*
 * Read the header type byte.
 *
 * It occupies bits 16-23 of configuration
 * register 0x0C.
 */
static int pci_read_header_type(uint8_t bus,uint8_t device,uint8_t function,uint8_t *header_type) {

    uint32_t value;

    if (pci_read_config32(
            bus,
            device,
            function,
            0x0C,
            &value
        ) != 0) {
        return -1;
    }

    *header_type = (uint8_t)(value >> 16);

    return 0;
}

/*
 * Store a matching PCI function.
 */
static void pci_store_device(pci_device_t *result,uint8_t bus,uint8_t device,uint8_t function,uint16_t vendor_id,uint16_t device_id,uint8_t header_type) {

    result->bus = bus;
    result->device = device;
    result->function = function;

    result->vendor_id = vendor_id;
    result->device_id = device_id;

    result->header_type = header_type;
}

/*
 * Search the PCI configuration space.
 *
 * Function zero determines whether a device is
 * multifunction. Additional functions are inspected
 * only when the multifunction bit is set.
 */
int pci_find_device(uint16_t vendor_id,uint16_t device_id,pci_device_t *result) {

    if (result == 0) {
        return -1;
    }

    for (uint32_t bus = 0; bus < PCI_MAX_BUSES; bus++) {

        for (uint32_t dev = 0; dev < PCI_MAX_DEVICES; dev++) {

            uint16_t found_vendor;
            uint16_t found_device;

            if (pci_read_identity(
                    (uint8_t)bus,
                    (uint8_t)dev,
                    0,
                    &found_vendor,
                    &found_device
                ) != 0) {
                continue;
            }

            uint8_t header_type;

            if (pci_read_header_type(
                    (uint8_t)bus,
                    (uint8_t)dev,
                    0,
                    &header_type
                ) != 0) {
                continue;
            }

            if (found_vendor == vendor_id &&
                found_device == device_id) {

                pci_store_device(
                    result,
                    (uint8_t)bus,
                    (uint8_t)dev,
                    0,
                    found_vendor,
                    found_device,
                    header_type
                );

                return 0;
            }

            /*
             * Bit 7 indicates a multifunction device.
             */
            if (!(header_type & 0x80u)) {
                continue;
            }

            for (uint32_t fn = 1;
                 fn < PCI_MAX_FUNCTIONS;
                 fn++) {

                if (pci_read_identity(
                        (uint8_t)bus,
                        (uint8_t)dev,
                        (uint8_t)fn,
                        &found_vendor,
                        &found_device
                    ) != 0) {
                    continue;
                }

                if (found_vendor == vendor_id &&
                    found_device == device_id) {

                    if (pci_read_header_type(
                            (uint8_t)bus,
                            (uint8_t)dev,
                            (uint8_t)fn,
                            &header_type
                        ) != 0) {
                        continue;
                    }

                    pci_store_device(
                        result,
                        (uint8_t)bus,
                        (uint8_t)dev,
                        (uint8_t)fn,
                        found_vendor,
                        found_device,
                        header_type
                    );

                    return 0;
                }
            }
        }
    }

    return -1;
}

/*
 * Decode one BAR without modifying PCI configuration.
 *
 * No BAR sizing probes are performed.
 */
int pci_read_bar(const pci_device_t *device,uint8_t bar_index,pci_bar_t *bar) {

    if (device == 0 || bar == 0) {
        return -1;
    }

    if (bar_index >= PCI_BAR_COUNT) {
        return -1;
    }

    /*
     * This implementation currently supports
     * standard type-0 endpoint headers.
     */
    if ((device->header_type & 0x7Fu) != 0) {
        return -1;
    }

    /*
     * An index following a 64-bit BAR is its upper
     * half, not an independent BAR.
     */
    if (bar_index > 0) {

        uint32_t previous;

        if (pci_read_config32(
                device->bus,
                device->device,
                device->function,
                (uint8_t)(0x10u + (bar_index - 1u) * 4u),
                &previous
            ) != 0) {
            return -1;
        }

        if (!(previous & 1u) &&
            (((previous >> 1) & 0x03u) == 0x02u)) {
            return -1;
        }

        /*
         * Determine whether an earlier 64-bit BAR occupies
         * this BAR slot as its upper half.
         */
        for (uint8_t previous_index = 0;
             previous_index < bar_index;
             previous_index++) {
        
            uint32_t previous;
        
            if (pci_read_config32(
                    device->bus,
                    device->device,
                    device->function,
                    (uint8_t)(0x10u + previous_index * 4u),
                    &previous
                ) != 0) {
                return -1;
            }
        
            if (previous == 0) {
                continue;
            }
        
            if (!(previous & 1u) &&
                (((previous >> 1) & 0x03u) == 0x02u)) {
        
                if (previous_index + 1u == bar_index) {
                    return -1;
                }
        
                previous_index++;
            }
        }
    }

    uint32_t low;

    if (pci_read_config32(
            device->bus,
            device->device,
            device->function,
            (uint8_t)(0x10u + bar_index * 4u),
            &low
        ) != 0) {
        return -1;
    }

    bar->base = 0;
    bar->is_io = 0;
    bar->is_64bit = 0;
    bar->prefetchable = 0;

    /*
     * An all-zero BAR is unused.
     */
    if (low == 0) {
        return 0;
    }

    /*
     * I/O-space BAR.
     */
    if (low & 1u) {

        bar->is_io = 1;
        bar->base = low & 0xFFFFFFFCu;

        return 0;
    }

    /*
     * Memory-space BAR.
     */
    uint32_t memory_type = (low >> 1) & 0x03u;

    bar->prefetchable = (uint8_t)((low >> 3) & 1u);

    if (memory_type == 0) {

        bar->base = low & 0xFFFFFFF0u;

        return 0;
    }

    /*
     * Below-1-MiB memory BAR.
     */
    if (memory_type == 1) {

        bar->base = low & 0x000FFFF0u;

        return 0;
    }

    /*
     * 64-bit memory BAR.
     */
    if (memory_type == 2) {

        if (bar_index >= PCI_BAR_COUNT - 1u) {
            return -1;
        }

        uint32_t high;

        if (pci_read_config32(
                device->bus,
                device->device,
                device->function,
                (uint8_t)(0x10u + (bar_index + 1u) * 4u),
                &high
            ) != 0) {
            return -1;
        }

        bar->is_64bit = 1;

        bar->base =
            ((uint64_t)high << 32) |
            (uint64_t)(low & 0xFFFFFFF0u);

        return 0;
    }

    /*
     * Reserved memory BAR type.
     */
    return -1;
}
