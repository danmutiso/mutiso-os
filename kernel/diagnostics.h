#ifndef DIAGNOSTICS_H
#define DIAGNOSTICS_H

#include <stdint.h>

/* Physical memory manager diagnostics. */
void diagnostics_pmm(int pmm_status);

/* Paging subsystem tests. */
void diagnostics_paging(void);

/* Kernel write-protection test. */
void diagnostics_write_protection(void);

/* Called by the page-fault ISR. */
typedef struct page_fault_frame page_fault_frame_t;
void page_fault_handler(uint32_t error_code,page_fault_frame_t *frame);

/* Called by the general-protection ISR. */
typedef struct general_protection_frame general_protection_frame_t;
void general_protection_handler(uint32_t error_code,general_protection_frame_t *frame);

void diagnostics_draw_dashboard(int pmm_status);
/* Kernel heap diagnostics. */
void diagnostics_heap(void);

/* Dynamic task lifecycle diagnostics. */
void diagnostics_scheduler(void);

int diagnostics_scheduler_complete(void);

/* CPU memory-type configuration diagnostics. */
void diagnostics_cpu_memory_types(void);

/* Intel GPU MMIO mapping diagnostics. */
void diagnostics_mmio(void);

#endif
