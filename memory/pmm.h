#ifndef PMM_H
#define PMM_H

#include <stdint.h>
#include "../boot/multiboot.h"

int pmm_init(multiboot_info_t *mbi);

uint32_t pmm_get_total_frames(void); /* frames tracked by the bitmap */
uint32_t pmm_get_available_frames(void);
uint32_t pmm_get_used_frames(void); /* frames currently marked occupied */
uint32_t pmm_get_free_frames(void); /* frames currently marked free */
uint32_t pmm_alloc_frame(void); /* allocate frames to process */
int pmm_free_frame(uint32_t physica_address); /* free an allocated frame */

#endif
