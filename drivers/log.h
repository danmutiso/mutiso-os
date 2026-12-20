#ifndef LOG_H
#define LOG_H

#include <stdint.h>

void log_write(const char* message);

void log_info(const char *message);
void log_warning(const char *message);
void log_error(const char *message);

void log_u32(const char *label, uint32_t value);
void log_u64(const char *label, uint64_t value);

void log_hex32(const char *label, uint32_t value);
void log_hex64(const char *label, uint64_t value);

#endif
