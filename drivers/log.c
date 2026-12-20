
#include <stdint.h>
#include "log.h"
#include "console.h"

#define LOG_BUFFER_SIZE 128u

static void append_char(char *buffer, uint32_t capacity, uint32_t *position, char character) {
    if (*position < capacity - 1) {
        buffer[(*position)++] = character;
    }
}

static void append_text(char *buffer, uint32_t capacity, uint32_t *position, const char *text) {

    if (text == 0)
        return;

    while (*text) {
        append_char(buffer, capacity, position, *text++);
    }
}

/* Divide a 64-bit value by ten without a 64-bit division instruction. */
static uint64_t divide_u64_by_10(uint64_t value,uint32_t *remainder) {

    uint64_t quotient = 0;
    uint32_t rem = 0;

    for (int bit = 63; bit >= 0; bit--) {
        rem = (rem << 1) | (uint32_t)((value >> bit) & 1u);

        if (rem >= 10u) {
            rem -= 10u;
            quotient |= (uint64_t)1 << bit;
        }
    }

    *remainder = rem;
    return quotient;
}

static void append_u64(char *buffer, uint32_t capacity, uint32_t *position, uint64_t value) {

    char digits[20];
    uint32_t count = 0;

    do {
        uint32_t remainder;
        value = divide_u64_by_10(value, &remainder);
        digits[count++] = '0' + remainder;
    } while (value != 0 && count < sizeof(digits));

    while (count > 0) {
        append_char(buffer, capacity, position, digits[--count]);
    }
}

static void append_hex(char *buffer, uint32_t capacity, uint32_t *position, uint64_t value, uint32_t digits) {

    static const char hex[] = "0123456789ABCDEF";
    append_text(buffer, capacity, position, "0x");

    for (int shift = (int)(digits * 4) - 4; shift >= 0; shift -= 4) {
        append_char(buffer, capacity, position, hex[(value >> shift) & 0xFu]);
    }
}

static void finish_log(char *buffer, uint32_t position) {
    buffer[position] = '\0';
    console_log(buffer);
}

static void log_level(const char *level, const char *message, uint8_t red, uint8_t green, uint8_t blue) {

    char prefix[16];
    uint32_t position = 0;

    append_char(prefix, sizeof(prefix), &position, '[');
    append_text(prefix, sizeof(prefix), &position, level);
    append_text(prefix, sizeof(prefix), &position, "] ");

    prefix[position] = '\0';

    console_log_colored(prefix, red, green, blue, message);
}

void log_write(const char *message) {
    console_log(message);
}

void log_info(const char *message) {
    log_level("INFO", message, 100, 210, 130);
}

void log_warning(const char *message) {
    log_level("WARN", message, 255, 165, 0);
}

void log_error(const char *message) {
    log_level("ERROR", message, 255, 70, 70);
}

void log_u32(const char *label, uint32_t value) {
    log_u64(label, value);
}

void log_u64(const char *label, uint64_t value) {
    char buffer[LOG_BUFFER_SIZE];
    uint32_t position = 0;

    append_text(buffer, sizeof(buffer), &position, label);
    append_u64(buffer, sizeof(buffer), &position, value);

    finish_log(buffer, position);
}

void log_hex32(const char *label, uint32_t value) {
    char buffer[LOG_BUFFER_SIZE];
    uint32_t position = 0;

    append_text(buffer, sizeof(buffer), &position, label);
    append_hex(buffer, sizeof(buffer), &position, value, 8);

    finish_log(buffer, position);
}

void log_hex64(const char *label, uint64_t value) {
    char buffer[LOG_BUFFER_SIZE];
    uint32_t position = 0;

    append_text(buffer, sizeof(buffer), &position, label);
    append_hex(buffer, sizeof(buffer), &position, value, 16);

    finish_log(buffer, position);
}
