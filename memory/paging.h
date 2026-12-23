#ifndef PAGING_H
#define PAGING_H

#include <stdint.h>

#define RECURSIVE_PAGE_DIRECTORY_INDEX 1023u

#define RECURSIVE_PAGE_TABLES  0xFFC00000u
#define RECURSIVE_PAGE_DIRECTORY 0xFFFFF000u

#define PAGE_SIZE 4096u
#define PAGE_SIZE_4MB 0x400000u

#define PAGE_PRESENT        0x001
#define PAGE_WRITABLE       0x002
#define PAGE_USER           0x004
#define PAGE_WRITE_THROUGH  0x008
#define PAGE_CACHE_DISABLE  0x010

/*
 * PAT selector for 4 KiB page-table entries.
 * Bit 7 has a different meaning in large-page PDEs.
 */
#define PAGE_PAT            0x080
#define PAGE_LARGE          0x080

#define PAGE_CACHE_FLAGS \
    (PAGE_WRITE_THROUGH | PAGE_CACHE_DISABLE)

#define PAGE_ALLOWED_FLAGS \
    (PAGE_WRITABLE | PAGE_CACHE_FLAGS)

#define PAGE_4K_ALLOWED_FLAGS \
    (PAGE_ALLOWED_FLAGS | PAGE_PAT)

#define PAGE_ADDRESS_MASK 0xFFFFF000u
#define PAGE_4MB_ADDRESS_MASK 0xFFC00000u

int paging_init(void);
int paging_enable(void);
int paging_map_page(uint32_t virtual_address, uint32_t physical_address, uint32_t flags);
int paging_unmap_page(uint32_t virtual_address);
int paging_get_physical_address(uint32_t virtual_address, uint32_t *physical_address);
int paging_get_page_flags(uint32_t virtual_address, uint32_t *flags);

/*
 * Map device memory using an uncached PAT configuration.
 *
 * virtual_address: requested virtual address
 * physical_address: device physical address
 * size: requested byte count
 * mapped_address: returned virtual address, including
 *                 the original physical page offset
 */
int paging_map_mmio(uint32_t virtual_address,uint32_t physical_address,uint32_t size,uint32_t *mapped_address);

/*
 * Remove a mapping previously created by paging_map_mmio().
 */
int paging_unmap_mmio(uint32_t mapped_address,uint32_t size);

#endif
