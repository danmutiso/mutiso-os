#include <stdint.h>

#include "i8042.h"
#include "port.h"

/* Controller ports */
#define I8042_DATA_PORT      0x60
#define I8042_STATUS_PORT    0x64
#define I8042_COMMAND_PORT   0x64

/* Status register bits */
#define I8042_OUTPUT_FULL    0x01
#define I8042_INPUT_FULL     0x02

/* Controller commands */
#define I8042_DISABLE_KBD    0xAD
#define I8042_DISABLE_AUX    0xA7
#define I8042_READ_CONFIG    0x20
#define I8042_WRITE_CONFIG   0x60
#define I8042_ENABLE_KBD     0xAE

/* Configuration byte bits */
#define I8042_CFG_IRQ1       0x01
#define I8042_CFG_IRQ12      0x02
#define I8042_CFG_KBD_CLOCK  0x10
#define I8042_CFG_AUX_CLOCK  0x20

/* Maximum polling attempts */
#define I8042_TIMEOUT_COUNT  1000000


/*
 * Wait until the controller input buffer is empty.
 */
static int i8042_wait_input_clear(void)
{
    uint32_t timeout = I8042_TIMEOUT_COUNT;

    while (timeout--) {

        if (!(inb(I8042_STATUS_PORT) & I8042_INPUT_FULL))
            return I8042_OK;
    }

    return I8042_TIMEOUT;
}


/*
 * Wait until the controller output buffer contains data.
 */
static int i8042_wait_output_full(void)
{
    uint32_t timeout = I8042_TIMEOUT_COUNT;

    while (timeout--) {

        if (inb(I8042_STATUS_PORT) & I8042_OUTPUT_FULL)
            return I8042_OK;
    }

    return I8042_TIMEOUT;
}


/*
 * Write a controller command.
 */
static int i8042_write_command(uint8_t command)
{
    if (i8042_wait_input_clear() != I8042_OK)
        return I8042_TIMEOUT;

    outb(I8042_COMMAND_PORT, command);
    io_wait();

    return I8042_OK;
}


/*
 * Write controller data.
 */
static int i8042_write_data(uint8_t data)
{
    if (i8042_wait_input_clear() != I8042_OK)
        return I8042_TIMEOUT;

    outb(I8042_DATA_PORT, data);
    io_wait();

    return I8042_OK;
}


/*
 * Read controller output data.
 */
static int i8042_read_data(uint8_t *data)
{
    if (!data)
        return I8042_READ_ERROR;

    if (i8042_wait_output_full() != I8042_OK)
        return I8042_TIMEOUT;

    *data = inb(I8042_DATA_PORT);

    return I8042_OK;
}


/*
 * Remove pending controller output.
 */
static int i8042_drain_output(void)
{
    uint32_t timeout = I8042_TIMEOUT_COUNT;

    while (timeout--) {

        uint8_t status = inb(I8042_STATUS_PORT);

        if (!(status & I8042_OUTPUT_FULL))
            return I8042_OK;

        (void)inb(I8042_DATA_PORT);
    }

    return I8042_TIMEOUT;
}


/*
 * Initialize the legacy keyboard controller.
 */
int i8042_init(void)
{
    uint8_t config;

    /* Disable both controller ports. */
    if (i8042_write_command(I8042_DISABLE_KBD) != I8042_OK)
        return I8042_TIMEOUT;

    if (i8042_write_command(I8042_DISABLE_AUX) != I8042_OK)
        return I8042_TIMEOUT;

    /* Remove pending output. */
    if (i8042_drain_output() != I8042_OK)
        return I8042_TIMEOUT;

    /* Request the controller configuration byte. */
    if (i8042_write_command(I8042_READ_CONFIG) != I8042_OK)
        return I8042_TIMEOUT;

    if (i8042_read_data(&config) != I8042_OK)
        return I8042_TIMEOUT;

    /*
     * Keyboard:
     *   IRQ1 enabled.
     *   Clock enabled.
     *
     * Auxiliary:
     *   IRQ12 disabled.
     *   Clock disabled.
     *
     * Preserve unrelated configuration bits,
     * including keyboard translation.
     */
    config |= I8042_CFG_IRQ1;
    config &= ~I8042_CFG_IRQ12;

    config &= ~I8042_CFG_KBD_CLOCK;
    config |= I8042_CFG_AUX_CLOCK;

    /* Write the updated configuration. */
    if (i8042_write_command(I8042_WRITE_CONFIG) != I8042_OK)
        return I8042_TIMEOUT;

    if (i8042_write_data(config) != I8042_OK)
        return I8042_TIMEOUT;

    /* Enable the keyboard port. */
    if (i8042_write_command(I8042_ENABLE_KBD) != I8042_OK)
        return I8042_TIMEOUT;

    return I8042_OK;
}
