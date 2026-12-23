#include <stdint.h>
#include <stddef.h>

#include "paging.h"
#include "pmm.h"
#include "../drivers/framebuffer.h"
#include "cpu.h"

static uint32_t page_directory_physical;
static uint8_t protected_page_tables[1024];

/* declare our page directory . this is a pointer to the page directory */
static uint32_t *page_directory;

/* pse state variable container */
static int pse_supported;
static int paging_active;

/* Configure the framebuffer PAT entry before mapping it. */
static int paging_configure_framebuffer_pat(void);

/*
 * Track mappings created through the MMIO interface.
 * Physical device memory is never owned by the PMM.
 */
#define MMIO_MAX_MAPPINGS 16u

typedef struct {
    uint32_t virtual_address;
    uint32_t physical_address;
    uint32_t size;
    uint32_t mapped_virtual_base;
    uint32_t mapped_size;
    uint32_t page_count;
    uint8_t active;
} mmio_mapping_t;

static mmio_mapping_t mmio_mappings[MMIO_MAX_MAPPINGS];

/* enable pse if its supported */
static int paging_enable_pse(void){

    if (!pse_supported) {
        return -1;
    }

    cpu_enable_pse();
    return 0;
}

/* we need to clean our page tables as we cannot assume that a frame given by the pmm has no content or old data. we must clean them */
static void paging_zero_page(uint32_t *page){
	for(uint32_t i = 0; i < 1024; i++){
		page[i] = 0;
	}
}

/* Return the virtual address of a page table. */
static uint32_t *paging_recursive_table(uint32_t directory_index){

    if (directory_index >= RECURSIVE_PAGE_DIRECTORY_INDEX) {
        return NULL;
    }

    uint32_t address = RECURSIVE_PAGE_TABLES + (directory_index * PAGE_SIZE);
    return (uint32_t *)address;
}

/* Return the recursive virtual address of the page directory. */
static uint32_t *paging_recursive_directory(void){
    return (uint32_t *)RECURSIVE_PAGE_DIRECTORY;
}

/* Return the page directory using the correct address for the current paging state. */
static uint32_t *paging_get_directory(void){
    if (paging_active) {
        return paging_recursive_directory();
    }

    return page_directory;
}

/* we create the function paging_get_page_table(uint32_t directory_index) so that it can help us in:
	1. Receiving a page-directory index.
	2. Check whether a page table already exists.
	3. If it exists, return it.
	4. If it doesn't, request a physical frame from PMM.
	5. Clear the frame.
	6. Connect it to the page directory.
*/
static uint32_t *paging_get_page_table(uint32_t directory_index){

    uint32_t *directory = paging_get_directory();

    if (directory == NULL) {
        return NULL;
    }

    if (directory_index >= 1024) {
        return NULL;
    }

    if (directory_index == RECURSIVE_PAGE_DIRECTORY_INDEX) {
        return NULL;
    }

    uint32_t pde = directory[directory_index];

    /* Reuse an existing page table. */
    if (pde & PAGE_PRESENT) {

        if (pde & PAGE_LARGE) {
            return NULL;
        }

        if (paging_active) {
            return paging_recursive_table(directory_index);
        }

        /* Before paging activation, use its identity-mapped address. */
        return (uint32_t *)(pde & PAGE_ADDRESS_MASK);
    }

    /* Allocate a physical frame for a new page table. */
    uint32_t table_physical = pmm_alloc_frame();

    if (table_physical == 0) {
        return NULL;
    }

    /* Bootstrap restriction: the frame must be identity accessible. */
    if (!paging_active && table_physical >= 0x00400000u) {
        pmm_free_frame(table_physical);
        return NULL;
    }

    /* Install the new page table in the directory. */
    directory[directory_index] =
        (table_physical & PAGE_ADDRESS_MASK) |
        PAGE_PRESENT |
        PAGE_WRITABLE;

    uint32_t *table;

    if (paging_active) {
        table = paging_recursive_table(directory_index);

        /* Flush a potentially cached non-present translation. */
        cpu_invalidate_page((uint32_t)table);
    } else {
        table = (uint32_t *)table_physical;
    }

    /* Initialize all page-table entries. */
    paging_zero_page(table);

    return table;
}

/*
 * Return an existing page table without allocating one.
 *
 * This helper is intended for inspection and preflight
 * operations where missing mappings must remain untouched.
 */
static uint32_t *paging_get_existing_page_table(uint32_t directory_index){
    
    uint32_t *directory = paging_get_directory();

    if (directory == NULL ||
        directory_index >= 1024 ||
        directory_index == RECURSIVE_PAGE_DIRECTORY_INDEX) {
        return NULL;
    }

    uint32_t pde = directory[directory_index];

    if (!(pde & PAGE_PRESENT) || (pde & PAGE_LARGE)) {
        return NULL;
    }

    if (paging_active) {
        return paging_recursive_table(directory_index);
    }

    return (uint32_t *)(pde & PAGE_ADDRESS_MASK);
}

int paging_map_page(uint32_t virtual_address, uint32_t physical_address, uint32_t flags){

    /* Both addresses must be aligned to 4 KiB boundaries. */
    if ((virtual_address & (PAGE_SIZE - 1)) != 0 || (physical_address & (PAGE_SIZE - 1)) != 0) {
        return -1;
    }

    /* Reject flags that are not supported by 4 KiB kernel mappings. */
    if (flags & ~PAGE_4K_ALLOWED_FLAGS) {
        return -1;
    }

    /* Extract the page-directory and page-table indexes. */
    uint32_t directory_index = (virtual_address >> 22) & 0x3FF;

    if (directory_index == RECURSIVE_PAGE_DIRECTORY_INDEX) {
        return -1;
    }

    uint32_t table_index = (virtual_address >> 12) & 0x3FF;

    /* Obtain the page table for this virtual address. */
    uint32_t *table = paging_get_page_table(directory_index);

    if (table == NULL) {
        return -1;
    }

    /* Check whether this virtual page is already mapped. */
    if (table[table_index] & PAGE_PRESENT) {

        /* Accept an existing mapping only if it points to the same frame. */
        uint32_t existing = table[table_index];

        if ((existing & PAGE_ADDRESS_MASK) == physical_address && (existing & 0xFFF) == (flags | PAGE_PRESENT)) {
            return 0;
        }

        /* Never silently replace a different physical mapping. */
        return -1;
    }

    /* Construct the page-table entry. */
    table[table_index] = physical_address | flags | PAGE_PRESENT;

    /* Invalidate any cached translation for this virtual address. */
    if (paging_active) {
        cpu_invalidate_page(virtual_address);
    }

    return 0;
}

static int paging_page_table_is_empty(uint32_t *table){

    if (table == NULL) {
        return 0;
    }

    for (uint32_t i = 0; i < 1024; i++) {

        if (table[i] & PAGE_PRESENT) {
            return 0;
        }
    }

    return 1;
}


int paging_unmap_page(uint32_t virtual_address){

    /* Virtual addresses must be aligned to 4 KiB. */
    if (virtual_address & (PAGE_SIZE - 1)) {
        return -1;
    }

    /* Extract the page-directory and page-table indexes. */
    uint32_t directory_index = (virtual_address >> 22) & 0x3FF;
    uint32_t table_index = (virtual_address >> 12) & 0x3FF;

    /* The recursive directory region is reserved. */
    if (directory_index == RECURSIVE_PAGE_DIRECTORY_INDEX) {
        return -1;
    }

    /* Obtain the page directory. */
    uint32_t *directory = paging_get_directory();

    if (directory == NULL) {
        return -1;
    }

    /* Check whether a page table exists. */
    uint32_t directory_entry = directory[directory_index];

    if (!(directory_entry & PAGE_PRESENT)) {
        return -1;
    }

    /* A large-page mapping cannot be unmapped using this function. */
    if (directory_entry & PAGE_LARGE) {
        return -1;
    }

    /* Access the existing page table without allocating another one. */
    uint32_t *table;

    if (paging_active) {
        table = paging_recursive_table(directory_index);
    } else {
        table = (uint32_t *)(directory_entry & PAGE_ADDRESS_MASK);
    }

    if (table == NULL) {
        return -1;
    }

    /* Check whether the requested page is mapped. */
    if (!(table[table_index] & PAGE_PRESENT)) {
        return -1;
    }

    /* Remove the mapping. */
    table[table_index] = 0;

    /* Invalidate the virtual address translation. */
    if (paging_active) {
        cpu_invalidate_page(virtual_address);
    }

    /* Reclaim the table if all its entries are now empty. */
    if (paging_page_table_is_empty(table) && !protected_page_tables[directory_index]) {

        /* Obtain the physical frame occupied by the page table. */
        uint32_t table_physical = directory_entry & PAGE_ADDRESS_MASK;

        /* Remove the page table from the directory. */
        directory[directory_index] = 0;

        if (paging_active) {

            /* Invalidate the recursive mapping of this page table. */
            uint32_t recursive_address =
                RECURSIVE_PAGE_TABLES + (directory_index * PAGE_SIZE);

            cpu_invalidate_page(recursive_address);
        }

        /* Return the page-table frame to the physical memory manager. */
        if (pmm_free_frame(table_physical) != 0) {
            return -1;
        }
    }

    return 0;
}

int paging_get_physical_address(uint32_t virtual_address, uint32_t *physical_address){

    /* Validate the output pointer. */
    if (physical_address == NULL) {
        return -1;
    }

    /* Extract the page-directory index. */
    uint32_t directory_index = (virtual_address >> 22) & 0x3FF;

    /* The recursive region is reserved for paging structures. */
    if (directory_index == RECURSIVE_PAGE_DIRECTORY_INDEX) {
        return -1;
    }

    /* Obtain the page directory. */
    uint32_t *directory = paging_get_directory();

    if (directory == NULL) {
        return -1;
    }

    uint32_t directory_entry = directory[directory_index];

    /* Check whether the directory entry is present. */
    if (!(directory_entry & PAGE_PRESENT)) {
        return -1;
    }

    /* Handle a 4 MiB large-page mapping. */
    if (directory_entry & PAGE_LARGE) {
        uint32_t offset = virtual_address & (PAGE_SIZE_4MB - 1);

        *physical_address =
            (directory_entry & PAGE_4MB_ADDRESS_MASK) | offset;

        return 0;
    }

    /* Obtain the page table. */
    uint32_t *table = paging_get_existing_page_table(directory_index);

    if (table == NULL) {
        return -1;
    }

    /* Extract the page-table index. */
    uint32_t table_index = (virtual_address >> 12) & 0x3FF;

    uint32_t page_entry = table[table_index];

    /* Check whether the page is mapped. */
    if (!(page_entry & PAGE_PRESENT)) {
        return -1;
    }

    /* Combine the physical frame with the original page offset. */
    *physical_address =
        (page_entry & PAGE_ADDRESS_MASK) |
        (virtual_address & (PAGE_SIZE - 1));

    return 0;
}

int paging_get_page_flags(uint32_t virtual_address, uint32_t *flags){

    /* Validate the output pointer. */
    if (flags == NULL) {
        return -1;
    }

    /* Extract the page-directory index. */
    uint32_t directory_index = (virtual_address >> 22) & 0x3FF;

    /* Reject the recursive paging region. */
    if (directory_index == RECURSIVE_PAGE_DIRECTORY_INDEX) {
        return -1;
    }

    /* Obtain the page directory. */
    uint32_t *directory = paging_get_directory();

    if (directory == NULL) {
        return -1;
    }

    uint32_t directory_entry = directory[directory_index];

    /* Check whether the directory entry is present. */
    if (!(directory_entry & PAGE_PRESENT)) {
        return -1;
    }

    /* Obtain the page-table index. */
    uint32_t table_index = (virtual_address >> 12) & 0x3FF;

    /* Handle large-page mappings separately. */
    if (directory_entry & PAGE_LARGE) {
        *flags = directory_entry & 0xFFF;
        return 0;
    }

    /* Obtain the existing page table. */
    uint32_t *table = paging_get_existing_page_table(directory_index);

    if (table == NULL) {
        return -1;
    }

    uint32_t page_entry = table[table_index];

    /* Check whether the page is mapped. */
    if (!(page_entry & PAGE_PRESENT)) {
        return -1;
    }

    /* Return the permission and status bits. */
    *flags = page_entry & 0xFFF;

    return 0;
}

static int paging_map_large_page(uint32_t virtual_address, uint32_t physical_address, uint32_t flags){
    /* Large pages require processor PSE support. */
    if (!pse_supported) {
        return -1;
    }

    /* Both addresses must be aligned to 4 MiB boundaries. */
    if ((virtual_address & (PAGE_SIZE_4MB - 1)) != 0 ||
        (physical_address & (PAGE_SIZE_4MB - 1)) != 0) {
        return -1;
    }

    /* Calculate the page-directory index. */
    uint32_t directory_index = virtual_address >> 22;

    /* Reject unsupported mapping permissions. */
    if (flags & ~PAGE_ALLOWED_FLAGS) {
        return -1;
    }

    /* Reject invalid indexes and the recursive paging slot. */
    if (directory_index >= 1024 ||
        directory_index == RECURSIVE_PAGE_DIRECTORY_INDEX) {
        return -1;
    }

    /* Obtain the directory using the current paging mechanism. */
    uint32_t *directory = paging_get_directory();

    /* Do not replace an existing mapping. */
    if (directory[directory_index] & PAGE_PRESENT) {
        return -1;
    }

    /* Construct the large-page directory entry. */
    /* Construct a supervisor-only large-page directory entry. */
    directory[directory_index] =(physical_address & PAGE_4MB_ADDRESS_MASK) | (flags & PAGE_ALLOWED_FLAGS) | PAGE_PRESENT |PAGE_LARGE;

    if (paging_active) {
        cpu_invalidate_page(virtual_address);
    }

    return 0;
}

/* identity mapping is where the physical address is equal to the virtual address . and in this case we will be identity mapping the first 4mb */
static int paging_identity_map_4mb(void)
{
    /* Map every 4 KiB frame within the first 4 MiB. */
    for (uint32_t address = PAGE_SIZE; address < PAGE_SIZE_4MB; address += PAGE_SIZE) {

        /* Map each physical address to the same virtual address. */
        if (paging_map_page(address, address, PAGE_WRITABLE) != 0) {
            return -1;
        }
    }

	protected_page_tables[0] = 1;
    return 0;
}

static int paging_map_framebuffer(void){

    /* Obtain the framebuffer's physical starting address. */
    uint64_t fb_start = (uintptr_t)framebuffer.address;

    if (fb_start == 0) {
        return -1;
    }

    /* Calculate the total framebuffer memory occupied. */
    uint64_t fb_size = (uint64_t)framebuffer.pitch * framebuffer.height;

    /* Reject invalid framebuffer information. */
    if (framebuffer.address == NULL || fb_size == 0) {
        return -1;
    }

    /* Calculate the exclusive ending physical address. */
    uint64_t fb_end = fb_start + fb_size;

    /* Ensure the framebuffer fits within the 32-bit address space. */
    if (fb_end > 0x100000000ULL || fb_end <= fb_start) {
        return -1;
    }

    /* Align the beginning down to a 4 KiB page boundary. */
    uint64_t map_start = fb_start & ~((uint64_t)PAGE_SIZE - 1);

    /* Align the ending address up to a 4 KiB boundary. */
    uint64_t map_end = (fb_end + PAGE_SIZE - 1) & ~((uint64_t)PAGE_SIZE - 1);

    /* Reject framebuffer mappings that overlap the recursive paging region. */
    if (map_end > RECURSIVE_PAGE_TABLES) {
        return -1;
    }

    /* Map every framebuffer page using identity mapping. */
    for (uint64_t address = map_start; address < map_end; address += PAGE_SIZE) {
        if (paging_map_page((uint32_t)address, (uint32_t)address, PAGE_WRITABLE | PAGE_PAT) != 0) {
            return -1;
        }
    }

    for (uint64_t address = map_start; address < map_end; address += PAGE_SIZE) {
        uint32_t directory_index = (uint32_t)(address >> 22);

        protected_page_tables[directory_index] = 1;
    }

    return 0;
}

/*
 * Verify that PAT entry 3 is configured as UC.
 *
 * With PCD=1 and PWT=1, a 4 KiB page selects
 * PAT entry 3 when the PAT bit is zero.
 */
static int paging_mmio_pat_ready(void)
{
    if (!cpu_supports_pat()) {
        return 0;
    }

    uint32_t low;
    uint32_t high;

    cpu_read_msr(0x277u, &low, &high);

    uint64_t pat =
        ((uint64_t)high << 32) | low;

    uint32_t entry =
        (uint32_t)((pat >> 24) & 0xFFu);

    return entry == 0;
}

/*
 * Map a physical device-memory range into virtual memory.
 *
 * Both addresses identify the first byte of the requested
 * range and must have matching page offsets.
 *
 * The returned address is the exact virtual address
 * corresponding to physical_address.
 */
int paging_map_mmio(uint32_t virtual_address,uint32_t physical_address,uint32_t size,uint32_t *mapped_address){

    if (mapped_address == NULL || size == 0) {
        return -1;
    }

    if (!paging_active || !paging_mmio_pat_ready()) {
        return -1;
    }

    /* The first byte must have matching page offsets. */
    uint32_t offset = physical_address & (PAGE_SIZE - 1u);

    if ((virtual_address & (PAGE_SIZE - 1u)) != offset) {
        return -1;
    }

    uint64_t physical_end =
        (uint64_t)physical_address + size;

    if (physical_end > 0x100000000ULL ||
        physical_end <= physical_address) {
        return -1;
    }

    uint64_t virtual_end =
        (uint64_t)virtual_address + size;

    if (virtual_end > RECURSIVE_PAGE_TABLES ||
        virtual_end <= virtual_address) {
        return -1;
    }

    uint32_t virtual_base =
        virtual_address & PAGE_ADDRESS_MASK;

    uint32_t physical_base =
        physical_address & PAGE_ADDRESS_MASK;

    uint64_t span =
        (uint64_t)offset + size;

    uint64_t aligned_size =
        (span + PAGE_SIZE - 1u) &
        ~((uint64_t)PAGE_SIZE - 1u);

    if (aligned_size == 0 ||
        aligned_size > 0xFFFFFFFFULL) {
        return -1;
    }

    uint32_t mapped_size = (uint32_t)aligned_size;

    uint32_t page_count = mapped_size / PAGE_SIZE;

    uint64_t virtual_mapping_end =
        (uint64_t)virtual_base + mapped_size;

    if (virtual_mapping_end > RECURSIVE_PAGE_TABLES ||
        virtual_mapping_end > 0x100000000ULL) {
        return -1;
    }

    /* Find a free registry entry. */
    uint32_t slot = MMIO_MAX_MAPPINGS;

    for (uint32_t i = 0; i < MMIO_MAX_MAPPINGS; i++) {
        if (!mmio_mappings[i].active) {
            slot = i;
            break;
        }
    }

    if (slot == MMIO_MAX_MAPPINGS) {
        return -1;
    }

    /*
    * Preflight every virtual page without allocating
    * page tables or changing existing mappings.
    */
    uint32_t *directory = paging_get_directory();

    if (directory == NULL) {
        return -1;
    }

    for (uint32_t i = 0; i < page_count; i++) {

        uint32_t address =
            virtual_base + (i * PAGE_SIZE);

        uint32_t directory_index =
            (address >> 22) & 0x3FFu;

        uint32_t table_index =
            (address >> 12) & 0x3FFu;

        uint32_t pde = directory[directory_index];

        if (!(pde & PAGE_PRESENT)) {
            continue;
        }

        /* Never replace a large-page mapping. */
        if (pde & PAGE_LARGE) {
            return -1;
        }

        uint32_t *table =
            paging_get_existing_page_table(directory_index);

        if (table == NULL) {
            return -1;
        }

        if (table[table_index] & PAGE_PRESENT) {
            return -1;
        }
    }

    /*
     * Map the range using uncached PAT entry 3.
     */
    uint32_t mapped_pages = 0;

    for (uint32_t i = 0; i < page_count; i++) {

        uint32_t virtual_page =
            virtual_base + (i * PAGE_SIZE);

        uint32_t physical_page =
            physical_base + (i * PAGE_SIZE);

        if (paging_map_page(
                virtual_page,
                physical_page,
                PAGE_WRITABLE | PAGE_CACHE_DISABLE |
                PAGE_WRITE_THROUGH
            ) != 0) {

            /* Roll back pages created by this operation. */
            while (mapped_pages > 0) {
                mapped_pages--;

                paging_unmap_page(
                    virtual_base + (mapped_pages * PAGE_SIZE)
                );
            }

            return -1;
        }

        mapped_pages++;
    }

    /* Register ownership only after all pages succeed. */
    mmio_mappings[slot].virtual_address = virtual_address;
    mmio_mappings[slot].physical_address = physical_address;
    mmio_mappings[slot].size = size;
    mmio_mappings[slot].mapped_virtual_base = virtual_base;
    mmio_mappings[slot].mapped_size = mapped_size;
    mmio_mappings[slot].page_count = page_count;
    mmio_mappings[slot].active = 1;

    *mapped_address = virtual_address;

    return 0;
}

/*
 * Unmap an exact range previously registered by
 * paging_map_mmio().
 */
int paging_unmap_mmio(uint32_t mapped_address,uint32_t size){
    
    if (size == 0 || !paging_active) {
        return -1;
    }

    for (uint32_t i = 0; i < MMIO_MAX_MAPPINGS; i++) {

        mmio_mapping_t *mapping = &mmio_mappings[i];

        if (!mapping->active) {
            continue;
        }

        if (mapping->virtual_address != mapped_address ||
            mapping->size != size) {
            continue;
        }

        /*
         * Verify every page before removing any mapping.
         */
        uint32_t expected_flags =
            PAGE_PRESENT |
            PAGE_WRITABLE |
            PAGE_CACHE_DISABLE |
            PAGE_WRITE_THROUGH;

        for (uint32_t page = 0;
             page < mapping->page_count;
             page++) {

            uint32_t address =
                mapping->mapped_virtual_base +
                (page * PAGE_SIZE);

            uint32_t physical_address;
            uint32_t flags;

            if (paging_get_physical_address(
                    address,
                    &physical_address
                ) != 0) {
                return -1;
            }

            if (paging_get_page_flags(address, &flags) != 0) {
                return -1;
            }

            uint32_t physical_base =
                mapping->physical_address & PAGE_ADDRESS_MASK;

            uint32_t expected_physical =
                physical_base + (page * PAGE_SIZE);

            if (physical_address != expected_physical ||
                (flags & expected_flags) != expected_flags) {
                return -1;
            }
        }

        /*
         * All pages passed verification.
         * Remove only the virtual mappings.
         */
        for (uint32_t page = 0;
             page < mapping->page_count;
             page++) {

            uint32_t address =
                mapping->mapped_virtual_base +
                (page * PAGE_SIZE);

            if (paging_unmap_page(address) != 0) {
                return -1;
            }
        }

        mapping->active = 0;

        return 0;
    }

    return -1;
}

int paging_init(void){

    /* Get the PSE support status. */
    pse_supported = cpu_supports_pse();

    /* Configure framebuffer Write Combining before mapping it. */
    if (paging_configure_framebuffer_pat() != 0) {
        return -1;
    }

    /* Allocate one physical frame for the page directory. */
    page_directory_physical = pmm_alloc_frame();

    if (page_directory_physical == 0) {
        return -1;
    }

    /* Keep the initial page directory within our bootstrap mapping. */
    if (page_directory_physical >= 0x00400000u) {
        pmm_free_frame(page_directory_physical);
        page_directory_physical = 0;
        return -1;
    }

    /* Access the directory through its current identity address. */
    page_directory = (uint32_t *)page_directory_physical;

    /* Clear all 1024 page-directory entries. */
    paging_zero_page(page_directory);

    /* Map the page directory into its own final entry. */
    page_directory[RECURSIVE_PAGE_DIRECTORY_INDEX] = (page_directory_physical & PAGE_ADDRESS_MASK) | PAGE_PRESENT | PAGE_WRITABLE;

    /* Identity-map the first 4 MiB of physical memory. */
    if (paging_identity_map_4mb() != 0) {
        return -1;
    }

    /* Map the complete framebuffer physical region. */
    if (paging_map_framebuffer() != 0) {
        return -1;
    }

    return 0;
}

/*
 * Configure PAT entry 4 as Write Combining for the framebuffer.
 *
 * Preserve all other PAT entries. Entry 3 must remain
 * Uncacheable because the MMIO mapper depends on it.
 *
 * This runs before our page tables are activated and
 * before any mapping selects PAT entry 4.
 */
static int paging_configure_framebuffer_pat(void)
{
    if (!cpu_supports_pat()) {
        return -1;
    }

    uint32_t low;
    uint32_t high;

    /* Read the current IA32_PAT register. */
    cpu_read_msr(0x277u, &low, &high);

    /* Verify that PAT entry 3 is still UC. */
    uint32_t entry3 = (low >> 24) & 0xFFu;

    if (entry3 != 0x00u) {
        return -1;
    }

    /* PAT entry 4 occupies bits 39:32. */
    uint32_t entry4 = high & 0xFFu;

    /* WC has the PAT memory-type encoding 0x01. */
    if (entry4 != 0x01u) {

        /* Preserve entries 5, 6 and 7. */
        uint32_t updated_high =
            (high & 0xFFFFFF00u) | 0x01u;

        /* Update PAT entry 4 only. */
        cpu_write_msr(0x277u, low, updated_high);

        /* Read back the register to verify the update. */
        uint32_t verify_low;
        uint32_t verify_high;

        cpu_read_msr(0x277u, &verify_low, &verify_high);

        if (verify_low != low ||
            verify_high != updated_high) {
            return -1;
        }
    }

    return 0;
}

int paging_enable(void){

    /* Ensure that the page directory has been initialized. */
    if (page_directory == NULL || page_directory_physical == 0) {
        return -1;
    }

    /* Enable 4 MiB page support if the CPU supports it. */
    if (pse_supported) {
        if (paging_enable_pse() != 0) {
            return -1;
        }
    }

    /* Tell the processor where our page directory is located. */
    cpu_load_cr3(page_directory_physical);

    /* Enable CPU write protection. */
    cpu_enable_write_protect();

    /* Enable virtual memory paging. */
    cpu_enable_paging();

    paging_active = 1;

    return 0;
}

