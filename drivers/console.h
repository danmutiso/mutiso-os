#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdint.h>

void console_set_region(uint32_t x, uint32_t y);

void console_init(void);
void console_clear(void);
void console_putc(char c);
void console_write(const char *text);
void console_newline(void);
void console_backspace(void);
void console_log(const char *message);
void console_cursor_set_visible(int visible);
void console_input_begin(void);
void console_input_update(const char *text, uint32_t length, uint32_t cursor_position);
void console_write_colored(const char *text, uint8_t red, uint8_t green, uint8_t blue);
void console_log_colored(const char *prefix, uint8_t red, uint8_t green, uint8_t blue, const char *message);

#endif
