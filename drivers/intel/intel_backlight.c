#include <stdint.h>

#include "intel_backlight.h"

#include "../../memory/paging.h"
#include "../../drivers/log.h"

/*
 * Hardware information for the ThinkPad X280.
 *
 * BAR0 size is based on the observed hardware configuration.
 * No PCI BAR sizing probes are performed.
 */
#define INTEL_GPU_VENDOR_ID       0x8086u
#define INTEL_GPU_DEVICE_ID       0x5917u

#define INTEL_GPU_BAR0_SIZE       0x01000000u

/*
 * The temporary diagnostic uses E0000000.
 * This driver uses the next 16 MiB window.
 */
#define INTEL_BACKLIGHT_VIRTUAL_BASE 0xE1000000u

/* GPU BAR0 register offsets. */
#define INTEL_BLC_PWM_CPU_CTL2    0x00048250u
#define INTEL_BLC_PWM_CPU_CTL     0x00048254u

#define INTEL_BLC_PWM_PCH_CTL1    0x000C8250u
#define INTEL_BLC_PWM_PCH_CTL2    0x000C8254u

/*
 * Driver-owned MMIO mapping.
 */
static uint32_t intel_backlight_mmio_base = 0;
static int intel_backlight_initialized = 0;

/*
 * Read one aligned 32-bit register.
 *
 * This function performs no writes.
 */
static int intel_backlight_read_register(
    uint32_t offset,
    uint32_t *value
) {

    if (value == 0 ||
        intel_backlight_mmio_base == 0) {
        return -1;
    }

    /* Register offsets must be 32-bit aligned. */
    if ((offset & 0x3u) != 0) {
        return -1;
    }

    /* Ensure the complete register fits inside BAR0. */
    if (offset > INTEL_GPU_BAR0_SIZE - sizeof(uint32_t)) {
        return -1;
    }

    volatile uint32_t *register_address =
        (volatile uint32_t *)(uintptr_t)(
            intel_backlight_mmio_base + offset
        );

    *value = *register_address;

    return 0;
}

/*
 * Read the current PCH PWM frequency and duty values.
 */
static int intel_backlight_read_pwm(
    uint32_t *frequency,
    uint32_t *duty
) {

    if (frequency == 0 || duty == 0 ||
        !intel_backlight_initialized) {
        return -1;
    }

    uint32_t data = 0;

    if (intel_backlight_read_register(
            INTEL_BLC_PWM_PCH_CTL2,
            &data
        ) != 0) {
        return -1;
    }

    *frequency = (data >> 16) & 0xFFFFu;
    *duty = data & 0xFFFFu;

    if (*frequency == 0 || *duty > *frequency)
        return -1;

    return 0;
}

/*
 * Return the current PWM duty percentage.
 */
int intel_backlight_get_brightness(uint32_t *percentage)
{
    if (percentage == 0)
        return -1;

    uint32_t frequency = 0;
    uint32_t duty = 0;

    if (intel_backlight_read_pwm(
            &frequency,
            &duty
        ) != 0) {
        return -1;
    }

    *percentage =
        (duty * 100u + frequency / 2u) / frequency;

    return 0;
}

/*
 * Set the PCH PWM duty percentage.
 *
 * The existing frequency field is preserved.
 */
int intel_backlight_set_brightness(uint32_t percentage)
{
    if (!intel_backlight_initialized ||
        percentage < 1 ||
        percentage > 100) {
        return -1;
    }

    uint32_t control = 0;

    if (intel_backlight_read_register(
            INTEL_BLC_PWM_PCH_CTL1,
            &control
        ) != 0) {
        return -1;
    }

    /* Do not change duty if the PCH PWM counter is disabled. */
    if ((control & (1u << 31)) == 0)
        return -1;

    uint32_t frequency = 0;
    uint32_t current_duty = 0;

    if (intel_backlight_read_pwm(
            &frequency,
            &current_duty
        ) != 0) {
        return -1;
    }

    /* Convert percentage into a PWM duty value. */
    uint32_t new_duty =
        (frequency * percentage + 50u) / 100u;

    if (new_duty > frequency)
        new_duty = frequency;

    /* Read the original register to preserve its frequency. */
    uint32_t original_data = 0;

    if (intel_backlight_read_register(
            INTEL_BLC_PWM_PCH_CTL2,
            &original_data
        ) != 0) {
        return -1;
    }

    uint32_t new_data =
        (original_data & 0xFFFF0000u) | new_duty;

    /*
     * Write only the PCH duty/frequency register.
     * The frequency field remains unchanged.
     */
    volatile uint32_t *register_address =
        (volatile uint32_t *)(uintptr_t)(
            intel_backlight_mmio_base +
            INTEL_BLC_PWM_PCH_CTL2
        );

    *register_address = new_data;

    /* Verify the hardware register accepted the new value. */
    uint32_t verified_data = 0;

    if (intel_backlight_read_register(
            INTEL_BLC_PWM_PCH_CTL2,
            &verified_data
        ) != 0) {
        return -1;
    }

    if ((verified_data >> 16) != frequency ||
        (verified_data & 0xFFFFu) != new_duty) {
        return -1;
    }

    return 0;
}

/*
 * Inspect the PCH PWM configuration.
 *
 * This function only examines previously read register values.
 * It does not access or modify GPU hardware.
 */
static int intel_backlight_inspect_pwm(
    uint32_t control,
    uint32_t data
) {

    /* Extract the 16-bit frequency and duty fields. */
    uint32_t frequency = (data >> 16) & 0xFFFFu;
    uint32_t duty = data & 0xFFFFu;

    /* A zero frequency cannot produce a valid duty ratio. */
    if (frequency == 0) {
        log_error("(INTEL BACKLIGHT) invalid PWM frequency");
        return -1;
    }

    /* Duty must never exceed the frequency divider. */
    if (duty > frequency) {
        log_error("(INTEL BACKLIGHT) invalid PWM duty cycle");
        return -1;
    }

    /* Calculate a rounded whole-number percentage. */
    uint32_t percentage =
        (duty * 100u + frequency / 2u) / frequency;

    log_info("(INTEL BACKLIGHT) PWM inspection:");

    log_u32(
        "(INTEL BACKLIGHT) frequency divider: ",
        frequency
    );

    log_u32(
        "(INTEL BACKLIGHT) duty cycle: ",
        duty
    );

    log_u32(
        "(INTEL BACKLIGHT) duty percentage: ",
        percentage
    );

    /* Inspect the documented PCH PWM enable bit. */
    if (control & (1u << 31)) {
        log_info("(INTEL BACKLIGHT) PCH PWM counter enabled");
    } else {
        log_warning("(INTEL BACKLIGHT) PCH PWM counter disabled");
    }

    /* Inspect the documented polarity bit. */
    if (control & (1u << 29)) {
        log_info("(INTEL BACKLIGHT) PWM polarity: active low");
    } else {
        log_info("(INTEL BACKLIGHT) PWM polarity: active high");
    }

    return 0;
}

/*
 * Initialize the Intel backlight driver.
 *
 * This implementation maps BAR0 and reads four
 * register values. It does not modify GPU registers.
 */
int intel_backlight_init(const pci_device_t *device) {

    if (device == 0 || intel_backlight_initialized) {
        log_error("(INTEL BACKLIGHT) invalid or repeated initialization");
        return -1;
    }

    log_info("(INTEL BACKLIGHT) initialization started");

    /*
     * Validate the expected GPU identity.
     */
    if (device->vendor_id != INTEL_GPU_VENDOR_ID ||
        device->device_id != INTEL_GPU_DEVICE_ID) {

        log_error("(INTEL BACKLIGHT) unsupported GPU");
        return -1;
    }

    /*
     * Decode BAR0 without modifying PCI configuration.
     */
    pci_bar_t bar0;

    if (pci_read_bar(device, 0, &bar0) != 0) {
        log_error("(INTEL BACKLIGHT) BAR0 decoding failed");
        return -1;
    }

    if (bar0.base == 0 ||
        bar0.is_io ||
        !bar0.is_64bit ||
        bar0.prefetchable ||
        bar0.base > 0xFFFFFFFFull ||
        (bar0.base & 0xFFFu)) {

        log_error("(INTEL BACKLIGHT) BAR0 attributes unsupported");
        return -1;
    }

    /*
     * Verify the complete physical range fits below 4 GiB.
     */
    if (bar0.base >
        0xFFFFFFFFull - (INTEL_GPU_BAR0_SIZE - 1u)) {

        log_error("(INTEL BACKLIGHT) BAR0 exceeds addressable range");
        return -1;
    }

    log_hex64("(INTEL BACKLIGHT) BAR0 physical base: ", bar0.base);

    /*
     * Establish a driver-owned uncached mapping.
     */
    uint32_t mapped_address = 0;

    if (paging_map_mmio(
            INTEL_BACKLIGHT_VIRTUAL_BASE,
            (uint32_t)bar0.base,
            INTEL_GPU_BAR0_SIZE,
            &mapped_address
        ) != 0) {

        log_error("(INTEL BACKLIGHT) MMIO mapping failed");
        return -1;
    }

    /*
     * Clean up if the mapping API returns an unexpected address.
     */
    if (mapped_address != INTEL_BACKLIGHT_VIRTUAL_BASE) {

        log_error("(INTEL BACKLIGHT) unexpected mapping address");

        if (paging_unmap_mmio(
                mapped_address,
                INTEL_GPU_BAR0_SIZE
            ) != 0) {

            log_error("(INTEL BACKLIGHT) mapping cleanup failed");
        }

        return -1;
    }

    intel_backlight_mmio_base = mapped_address;

    log_info("(INTEL BACKLIGHT) BAR0 mapping established");

    /*
     * Read the four registers.
     */
    uint32_t cpu_control = 0;
    uint32_t cpu_data = 0;
    uint32_t pch_control = 0;
    uint32_t pch_data = 0;

    int read_status = 0;

    if (intel_backlight_read_register(
            INTEL_BLC_PWM_CPU_CTL2,
            &cpu_control
        ) != 0) {
        read_status = -1;
    }

    if (intel_backlight_read_register(
            INTEL_BLC_PWM_CPU_CTL,
            &cpu_data
        ) != 0) {
        read_status = -1;
    }

    if (intel_backlight_read_register(
            INTEL_BLC_PWM_PCH_CTL1,
            &pch_control
        ) != 0) {
        read_status = -1;
    }

    if (intel_backlight_read_register(
            INTEL_BLC_PWM_PCH_CTL2,
            &pch_data
        ) != 0) {
        read_status = -1;
    }

    /*
     * Release the mapping if any read failed.
     */
    if (read_status != 0) {

        log_error("(INTEL BACKLIGHT) register read failed");

        if (paging_unmap_mmio(
                mapped_address,
                INTEL_GPU_BAR0_SIZE
            ) != 0) {

            log_error("(INTEL BACKLIGHT) mapping cleanup failed");
        }

        intel_backlight_mmio_base = 0;

        return -1;
    }

    /*
     * Report raw register values.
     * No assumptions about individual bit meanings.
     */
    log_hex32("(INTEL BACKLIGHT) CPU control: ", cpu_control);
    log_hex32("(INTEL BACKLIGHT) CPU data: ", cpu_data);

    log_hex32("(INTEL BACKLIGHT) PCH control: ", pch_control);
    log_hex32("(INTEL BACKLIGHT) PCH data: ", pch_data);

    if (intel_backlight_inspect_pwm(
            pch_control,
            pch_data
        ) != 0) {

        log_warning("(INTEL BACKLIGHT) PWM inspection incomplete");
    }

    intel_backlight_initialized = 1;

    log_info("(INTEL BACKLIGHT) read-only initialization completed");

    return 0;
}
