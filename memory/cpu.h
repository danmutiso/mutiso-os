#ifndef CPU_H
#define CPU_H

#include <stdint.h>

void cpu_cpuid(uint32_t leaf, uint32_t *eax, uint32_t *ebx, uint32_t *ecx, uint32_t *edx);
int cpu_supports_pse(void);
void cpu_enable_pse(void);
void cpu_load_cr3(uint32_t page_directory_address);
void cpu_enable_paging(void);
void cpu_invalidate_page(uint32_t virtual_address);
void cpu_enable_write_protect(void);
uint32_t cpu_read_cr2(void);
uint32_t cpu_save_interrupt_state(void);
void cpu_restore_interrupt_state(uint32_t flags);
int cpu_supports_pat(void);
int cpu_supports_mtrr(void);
void cpu_read_msr(uint32_t msr, uint32_t *low, uint32_t *high);
void cpu_write_msr(uint32_t msr, uint32_t low, uint32_t high);
int cpu_get_physical_address_width(uint8_t *width);

#endif
