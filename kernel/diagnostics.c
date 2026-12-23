#include <stdint.h>
#include "diagnostics.h"
#include "../drivers/log.h"
#include "../drivers/console.h"
#include "../memory/pmm.h"
#include "../memory/paging.h"
#include "../memory/cpu.h"
#include "../interrupts/pit.h"
#include "dashboard.h"
#include "../memory/heap.h"
#include "scheduler.h"
#include "../drivers/pci/pci.h"
#include "../drivers/framebuffer.h"

/* State used by the controlled page-fault test. */
static volatile int expected_page_fault = 0;
static volatile int page_fault_test_passed = 0;

extern void page_fault_test_recovery(void);
extern int test_protected_write(uint32_t address);
extern void test_protected_write_fault_instruction(void);

/* diagnostics for physcial memory manager (pmm)*/
void diagnostics_pmm(int pmm_status){

    if (pmm_status != 0) {
        log_error("(PMM) initialization failed");
        return;
    }

    log_info("(PMM) initialized");

    uint32_t free_before = pmm_get_free_frames();
    uint32_t used_before = pmm_get_used_frames();

    /* Allocate one physical frame. */
    uint32_t allocated_address = pmm_alloc_frame();

    if (allocated_address == 0) {
        log_error("(PMM) allocation failed");
        return;
    }

    /* Verify allocation changed the counters. */
    if (pmm_get_free_frames() == free_before - 1 &&
        pmm_get_used_frames() == used_before + 1) {

        log_info("(PMM) allocation test passed");

    } else {
        log_error("(PMM) allocation counter test failed");
    }

    /* Release the allocated frame. */
    if (pmm_free_frame(allocated_address) == 0) {

        if (pmm_get_free_frames() == free_before &&
            pmm_get_used_frames() == used_before) {

            log_info("(PMM) free test passed");

        } else {
            log_error("(PMM) free counter test failed");
        }

    } else {
        log_error("(PMM) free operation failed");
    }

    /* Report physical memory statistics. */
    log_u32("(PMM) tracked: ", pmm_get_total_frames());
    log_u32("(PMM) available: ", pmm_get_available_frames());
    log_u32("(PMM) used: ", pmm_get_used_frames());
    log_u32("(PMM) free: ", pmm_get_free_frames());
}


static void test_paging_lifecycle(void){

    const uint32_t test_virtual_address = 0x40000000u;
    const uint32_t test_offset = 0x123u;

    uint32_t free_before = pmm_get_free_frames();

    /* Allocate a physical frame for the test. */
    uint32_t test_physical_address = pmm_alloc_frame();

    if (test_physical_address == 0) {
        log_error("(PAGING TEST) physical allocation failed");
        return;
    }

    /* Map the physical frame into our temporary virtual address. */
    if (paging_map_page(
            test_virtual_address,
            test_physical_address,
            PAGE_WRITABLE) != 0) {

        log_error("(PAGING TEST) mapping failed");
        pmm_free_frame(test_physical_address);
        return;
    }

    log_info("(PAGING TEST) mapping passed");

    /* Verify virtual-to-physical translation, including the offset. */
    uint32_t translated_address = 0;

    if (paging_get_physical_address(
            test_virtual_address + test_offset,
            &translated_address) == 0 &&
        translated_address == test_physical_address + test_offset) {

        log_info("(PAGING TEST) translation passed");

    } else {
        log_error("(PAGING TEST) translation failed");
    }

    /* Remove the temporary mapping. */
    if (paging_unmap_page(test_virtual_address) != 0) {
        log_error("(PAGING TEST) unmapping failed");
        return;
    }

    log_info("(PAGING TEST) unmapping passed");

    /* Verify that the virtual address is no longer mapped. */
    if (paging_get_physical_address(
            test_virtual_address,
            &translated_address) != 0) {

        log_info("(PAGING TEST) unmapped verification passed");

    } else {
        log_error("(PAGING TEST) unmapped verification failed");
    }

    /* Verify that the empty page table was reclaimed. */
    if (pmm_get_free_frames() == free_before - 1) {
        log_info("(PAGING TEST) page table reclamation passed");
    } else {
        log_error("(PAGING TEST) page table reclamation failed");
    }

    /* Release our original physical frame. */
    if (pmm_free_frame(test_physical_address) == 0 &&
        pmm_get_free_frames() == free_before) {

        log_info("(PAGING TEST) physical frame release passed");

    } else {
        log_error("(PAGING TEST) physical frame release failed");
    }
}


static void test_paging_permissions(void){

    const uint32_t test_virtual_address = 0x40000000u;

    uint32_t physical_address = pmm_alloc_frame();

    if (physical_address == 0) {
        log_error("(PERMISSION TEST) allocation failed");
        return;
    }

    uint32_t flags = 0;

    /* Create a supervisor-only read-only mapping. */
    if (paging_map_page(
            test_virtual_address,
            physical_address,
            0) != 0) {

        log_error("(PERMISSION TEST) read-only mapping failed");
        pmm_free_frame(physical_address);
        return;
    }

    log_info("(PERMISSION TEST) read-only mapping passed");

    /* Inspect the actual page-table entry. */
    if (paging_get_page_flags(test_virtual_address, &flags) == 0 &&
        (flags & PAGE_PRESENT) &&
        !(flags & PAGE_WRITABLE) &&
        !(flags & PAGE_USER)) {

        log_info("(PERMISSION TEST) read-only flags passed");

    } else {
        log_error("(PERMISSION TEST) read-only flags failed");
    }

    /* Remove the read-only mapping. */
    if (paging_unmap_page(test_virtual_address) != 0) {
        log_error("(PERMISSION TEST) read-only unmapping failed");
        return;
    }

    /* Create a writable supervisor-only mapping. */
    if (paging_map_page(
            test_virtual_address,
            physical_address,
            PAGE_WRITABLE) != 0) {

        log_error("(PERMISSION TEST) writable mapping failed");
        pmm_free_frame(physical_address);
        return;
    }

    log_info("(PERMISSION TEST) writable mapping passed");

    /* Inspect the writable mapping. */
    if (paging_get_page_flags(test_virtual_address, &flags) == 0 &&
        (flags & PAGE_PRESENT) &&
        (flags & PAGE_WRITABLE) &&
        !(flags & PAGE_USER)) {

        log_info("(PERMISSION TEST) writable flags passed");

    } else {
        log_error("(PERMISSION TEST) writable flags failed");
    }

    /* Remove the writable mapping. */
    if (paging_unmap_page(test_virtual_address) != 0) {
        log_error("(PERMISSION TEST) writable unmapping failed");
        return;
    }

    /* Release the physical frame. */
    if (pmm_free_frame(physical_address) == 0) {
        log_info("(PERMISSION TEST) frame release passed");
    } else {
        log_error("(PERMISSION TEST) frame release failed");
    }
}

static void test_framebuffer_pat_mapping(void)
{
    if (framebuffer.address == NULL ||
        framebuffer.pitch == 0 ||
        framebuffer.height == 0) {

        log_error("(FRAMEBUFFER PAT) invalid framebuffer information");
        return;
    }

    uint64_t fb_start = (uintptr_t)framebuffer.address;
    uint64_t fb_size =
        (uint64_t)framebuffer.pitch * framebuffer.height;

    uint64_t fb_end = fb_start + fb_size;

    if (fb_end <= fb_start || fb_end > 0x100000000ULL) {
        log_error("(FRAMEBUFFER PAT) invalid framebuffer range");
        return;
    }

    uint64_t map_start =
        fb_start & ~((uint64_t)PAGE_SIZE - 1);

    uint64_t map_end =
        (fb_end + PAGE_SIZE - 1) &
        ~((uint64_t)PAGE_SIZE - 1);

    uint32_t expected_flags =
        PAGE_PRESENT | PAGE_WRITABLE | PAGE_PAT;

    uint32_t checked_pages = 0;

    for (uint64_t address = map_start;
         address < map_end;
         address += PAGE_SIZE) {

        uint32_t flags = 0;
        uint32_t physical_address = 0;

        if (paging_get_page_flags(
                (uint32_t)address,
                &flags) != 0) {

            log_error("(FRAMEBUFFER PAT) page missing");
            return;
        }

        if (paging_get_physical_address(
                (uint32_t)address,
                &physical_address) != 0 ||
            physical_address != (uint32_t)address) {

            log_error("(FRAMEBUFFER PAT) identity mapping failed");
            return;
        }

        if ((flags & (PAGE_PRESENT |
                      PAGE_WRITABLE |
                      PAGE_PAT)) != expected_flags ||
            (flags & (PAGE_USER |
                      PAGE_CACHE_FLAGS)) != 0) {

            log_error("(FRAMEBUFFER PAT) page flags incorrect");
            return;
        }

        checked_pages++;
    }

    log_info("(FRAMEBUFFER PAT) mapping verification passed");
    log_u32("(FRAMEBUFFER PAT) verified pages: ", checked_pages);
}

void diagnostics_paging(void){
    test_paging_lifecycle();
    test_paging_permissions();
    test_framebuffer_pat_mapping();
}

/* Stack frame passed to the page-fault handler by the ISR. */
struct page_fault_frame {

    /* Registers saved by PUSHA. */
    uint32_t edi;
    uint32_t esi;
    uint32_t ebp;
    uint32_t original_esp;
    uint32_t ebx;
    uint32_t edx;
    uint32_t ecx;
    uint32_t eax;

    /* Values pushed automatically by the CPU. */
    uint32_t error_code;
    uint32_t eip;
    uint32_t cs;
    uint32_t eflags;
};

/* Stack frame passed to the general-protection handler. */
struct general_protection_frame {

    /* Registers saved by PUSHA. */
    uint32_t edi;
    uint32_t esi;
    uint32_t ebp;
    uint32_t original_esp;
    uint32_t ebx;
    uint32_t edx;
    uint32_t ecx;
    uint32_t eax;

    /* Values pushed automatically by the CPU. */
    uint32_t error_code;
    uint32_t eip;
    uint32_t cs;
    uint32_t eflags;
};

/* Explain the reason for a page fault. */
static void log_page_fault_reason(uint32_t error_code)
{
    log_write("Page fault details:");

    log_write((error_code & 1)
        ? " - Protection violation"
        : " - Non-present page");

    log_write((error_code & 2)
        ? " - Write access"
        : " - Read access");

    log_write((error_code & 4)
        ? " - User-mode access"
        : " - Supervisor-mode access");

    if (error_code & 8) {
        log_write(" - Reserved bit violation");
    }

    if (error_code & 16) {
        log_write(" - Instruction fetch");
    }
}


/* Handle CPU page faults. */
void page_fault_handler(uint32_t error_code, page_fault_frame_t *frame)
{
    uint32_t fault_address = cpu_read_cr2();

    /*
     * Recover only from the exact write-protection fault
     * deliberately generated by our test.
     */
    if (expected_page_fault &&
        fault_address == 0x40000000u &&
        error_code == 0x00000003u &&
        (frame->cs & 3u) == 0 &&
        frame->eip == (uint32_t)test_protected_write_fault_instruction) {

        expected_page_fault = 0;
        page_fault_test_passed = 1;

        log_info("(WP TEST) expected protection fault detected");
        log_info("(WP TEST) recovery accepted");

        frame->eip = (uint32_t)page_fault_test_recovery;

        return;
    }

    /* All unexpected faults remain fatal. */
    log_error("========== PAGE FAULT ==========");

    log_hex32("Faulting virtual address: ", fault_address);
    log_hex32("Error code: ", error_code);

    log_page_fault_reason(error_code);

    log_hex32("Saved instruction pointer: ", frame->eip);
    log_hex32("Saved code segment: ", frame->cs);
    log_hex32("Saved flags: ", frame->eflags);

    log_error("Unexpected page fault. Kernel halted.");

    __asm__ volatile ("cli" ::: "memory");

    for (;;) {
        __asm__ volatile ("hlt");
    }
}

/* Handle general-protection faults. */
void general_protection_handler(uint32_t error_code,general_protection_frame_t *frame){

    log_error("========== GENERAL PROTECTION FAULT ==========");

    log_hex32("Error code: ", error_code);
    log_hex32("Saved instruction pointer: ", frame->eip);
    log_hex32("Saved code segment: ", frame->cs);
    log_hex32("Saved flags: ", frame->eflags);

    log_error("Unexpected general-protection fault. Kernel halted.");

    __asm__ volatile ("cli" ::: "memory");

    for (;;) {
        __asm__ volatile ("hlt");
    }
}

void diagnostics_write_protection(void){

    const uint32_t test_virtual_address = 0x40000000u;

    /* Reset the test result before every run. */
    page_fault_test_passed = 0;

    log_info("(WP TEST) starting kernel write-protection test");

    uint32_t physical_address = pmm_alloc_frame();

    if (physical_address == 0) {
        log_error("(WP TEST) physical allocation failed");
        return;
    }

    /* Map the frame as supervisor-only and read-only. */
    if (paging_map_page(
            test_virtual_address,
            physical_address,
            0) != 0) {

        log_error("(WP TEST) read-only mapping failed");
        pmm_free_frame(physical_address);
        return;
    }

    log_info("(WP TEST) read-only mapping established");
    log_info("(WP TEST) attempting supervisor-mode write");

    /* Expect the deliberate write-protection fault. */
    expected_page_fault = 1;

    int result = test_protected_write(test_virtual_address);

    /* Clear the expectation in case no fault occurred. */
    expected_page_fault = 0;

    if (result == 1 && page_fault_test_passed) {
        log_info("(WP TEST) write protection passed");
        log_info("(WP TEST) fault recovery passed");
    } else {
        log_error("(WP TEST) FAILED: unexpected write result");
    }

    /* Remove the virtual mapping before releasing its frame. */
    if (paging_unmap_page(test_virtual_address) != 0) {
        log_error("(WP TEST) unmapping failed");
        log_error("(WP TEST) physical frame retained for safety");
        return;
    }

    log_info("(WP TEST) unmapping passed");

    /* Release the physical data frame. */
    if (pmm_free_frame(physical_address) != 0) {
        log_error("(WP TEST) physical frame release failed");
        return;
    }

    log_info("(WP TEST) physical frame release passed");
}

static void format_memory_mib(uint32_t frames, char *buffer){

    uint32_t whole_mib = frames / 256;
    uint32_t decimal = ((frames % 256) * 10) / 256;

    char digits[10];
    uint32_t digit_count = 0;
    uint32_t position = 0;

    do {
        digits[digit_count++] = '0' + (whole_mib % 10);
        whole_mib /= 10;
    } while (whole_mib > 0);

    while (digit_count > 0) {
        buffer[position++] = digits[--digit_count];
    }

    buffer[position++] = '.';
    buffer[position++] = '0' + decimal;

    const char *unit = " MiB";

    while (*unit) {
        buffer[position++] = *unit++;
    }

    buffer[position] = '\0';
}

static void format_frame_count(uint32_t frames, char *buffer){

    char digits[10];
    uint32_t digit_count = 0;
    uint32_t position = 0;

    do {
        digits[digit_count++] = '0' + (frames % 10);
        frames /= 10;
    } while (frames > 0);

    while (digit_count > 0) {
        buffer[position++] = digits[--digit_count];
    }

    const char *unit = " FR";

    while (*unit) {
        buffer[position++] = *unit++;
    }

    buffer[position] = '\0';
}

static void format_uptime(char *buffer){

    uint32_t hours = pit_get_hours();
    uint32_t minutes = pit_get_minutes();
    uint32_t seconds = pit_get_seconds();

    char digits[10];
    uint32_t digit_count = 0;
    uint32_t position = 0;

    do {
        digits[digit_count++] = '0' + (hours % 10);
        hours /= 10;
    } while (hours > 0);

    if (digit_count < 2) {
        digits[digit_count++] = '0';
    }

    while (digit_count > 0) {
        buffer[position++] = digits[--digit_count];
    }

    buffer[position++] = ':';

    buffer[position++] = '0' + (minutes / 10);
    buffer[position++] = '0' + (minutes % 10);

    buffer[position++] = ':';

    buffer[position++] = '0' + (seconds / 10);
    buffer[position++] = '0' + (seconds % 10);

    buffer[position] = '\0';
}

void diagnostics_draw_dashboard(int pmm_status){

    char available_memory[16];
    char free_memory[16];

    char available_frames[16];
    char free_frames[16];

    char uptime[16];

    format_memory_mib(
        pmm_get_available_frames(),
        available_memory
    );

    format_memory_mib(
        pmm_get_free_frames(),
        free_memory
    );

    format_frame_count(
        pmm_get_available_frames(),
        available_frames
    );

    format_frame_count(
        pmm_get_free_frames(),
        free_frames
    );

    format_uptime(uptime);

    dashboard_metric_t metrics[] = {
        {
            "PMM",
            pmm_status == 0 ? "READY" : "FAILED",
            pmm_status == 0 ? DASHBOARD_READY : DASHBOARD_ERROR
        },
        {
            "UPTIME",
            uptime,
            DASHBOARD_DATA
        },
        {
            "AVAIL",
            available_memory,
            DASHBOARD_DATA
        },
        {
            "AVAIL FR",
            available_frames,
            DASHBOARD_DATA
        },
        {
            "FREE",
            free_memory,
            DASHBOARD_DATA
        },
        {
            "FREE FR",
            free_frames,
            DASHBOARD_DATA
        },
        {
            "CONSOLE",
            "0",
            DASHBOARD_DATA
        }
    };

    dashboard_draw(
        metrics,
        sizeof(metrics) / sizeof(metrics[0])
    );
}


void diagnostics_heap(void){

    void *first = 0;
    void *second = 0;
    void *third = 0;
    void *merged = 0;
    void *large = 0;

    /* -----------------------------------------------------
       1. INITIAL HEAP INTEGRITY
       ----------------------------------------------------- */

    if (heap_validate() == 0) {
        log_info("(HEAP TEST) initial integrity passed");
    } else {
        log_error("(HEAP TEST) initial integrity failed");
        return;
    }

    /* Freeing NULL must be harmless. */
    if (kfree(0) == 0) {
        log_info("(HEAP TEST) NULL free passed");
    } else {
        log_error("(HEAP TEST) NULL free failed");
        return;
    }

    /* -----------------------------------------------------
       2. BASIC ALLOCATION AND SPLITTING
       ----------------------------------------------------- */

    uint32_t frames_before = pmm_get_free_frames();

    first = kmalloc(128);
    second = kmalloc(128);
    third = kmalloc(128);

    uint32_t frames_after = pmm_get_free_frames();

    if (first == 0 || second == 0 || third == 0) {
        log_error("(HEAP TEST) basic allocation failed");

        if (first != 0) kfree(first);
        if (second != 0) kfree(second);
        if (third != 0) kfree(third);

        return;
    }

    log_info("(HEAP TEST) basic allocation passed");

    /*
     * All three allocations must fit inside the already
     * committed heap page without allocating another frame.
     */
    if (frames_before == frames_after) {
        log_info("(HEAP TEST) block splitting passed");
    } else {
        log_error("(HEAP TEST) block splitting failed");

        kfree(first);
        kfree(second);
        kfree(third);
        return;
    }

    if (heap_validate() != 0) {
        log_error("(HEAP TEST) integrity after splitting failed");

        kfree(first);
        kfree(second);
        kfree(third);
        return;
    }

    log_info("(HEAP TEST) integrity after splitting passed");

    /* -----------------------------------------------------
       3. ALIGNMENT
       ----------------------------------------------------- */

    if (((uintptr_t)first % 8u) == 0 &&
        ((uintptr_t)second % 8u) == 0 &&
        ((uintptr_t)third % 8u) == 0) {

        log_info("(HEAP TEST) alignment passed");

    } else {
        log_error("(HEAP TEST) alignment failed");

        kfree(first);
        kfree(second);
        kfree(third);
        return;
    }

    /* -----------------------------------------------------
       4. MEMORY READ/WRITE
       ----------------------------------------------------- */

    uint8_t *first_bytes = (uint8_t *)first;
    uint8_t *second_bytes = (uint8_t *)second;
    uint8_t *third_bytes = (uint8_t *)third;

    for (uint32_t i = 0; i < 128; i++) {
        first_bytes[i] = 0x11;
        second_bytes[i] = 0x22;
        third_bytes[i] = 0x33;
    }

    int memory_test_passed = 1;

    for (uint32_t i = 0; i < 128; i++) {
        if (first_bytes[i] != 0x11 ||
            second_bytes[i] != 0x22 ||
            third_bytes[i] != 0x33) {

            memory_test_passed = 0;
            break;
        }
    }

    if (!memory_test_passed) {
        log_error("(HEAP TEST) memory read/write failed");

        kfree(first);
        kfree(second);
        kfree(third);
        return;
    }

    log_info("(HEAP TEST) memory read/write passed");

    /* -----------------------------------------------------
       5. INVALID POINTER REJECTION
       ----------------------------------------------------- */

    if (kfree((void *)((uintptr_t)first + 1)) == -1) {
        log_info("(HEAP TEST) invalid pointer rejection passed");
    } else {
        log_error("(HEAP TEST) invalid pointer rejection failed");

        kfree(first);
        kfree(second);
        kfree(third);
        return;
    }

    /* -----------------------------------------------------
       6. FREEING AND COALESCING
       ----------------------------------------------------- */

    if (kfree(first) != 0) {
        log_error("(HEAP TEST) first free failed");
        return;
    }

    first = 0;

    if (kfree(second) != 0) {
        log_error("(HEAP TEST) second free failed");

        kfree(third);
        return;
    }

    /* Double-free must be rejected. */
    if (kfree(second) == -1) {
        log_info("(HEAP TEST) double-free rejection passed");
    } else {
        log_error("(HEAP TEST) double-free rejection failed");

        kfree(third);
        return;
    }

    second = 0;

    if (heap_validate() != 0) {
        log_error("(HEAP TEST) integrity after coalescing failed");

        kfree(third);
        return;
    }

    log_info("(HEAP TEST) integrity after coalescing passed");

    /* The first two neighbouring blocks should now be merged. */
    merged = kmalloc(200);

    if (merged == 0) {
        log_error("(HEAP TEST) coalescing allocation failed");

        kfree(third);
        return;
    }

    log_info("(HEAP TEST) coalescing passed");

    if (kfree(merged) != 0) {
        log_error("(HEAP TEST) merged block free failed");
        return;
    }

    merged = 0;

    if (kfree(third) != 0) {
        log_error("(HEAP TEST) third block free failed");
        return;
    }

    third = 0;

    if (heap_validate() != 0) {
        log_error("(HEAP TEST) integrity after freeing blocks failed");
        return;
    }

    log_info("(HEAP TEST) integrity after freeing blocks passed");

    /* -----------------------------------------------------
       7. HEAP EXPANSION
       ----------------------------------------------------- */

    uint32_t free_before = pmm_get_free_frames();

    large = kmalloc(8192);

    uint32_t free_after = pmm_get_free_frames();

    if (large == 0) {
        log_error("(HEAP TEST) expansion allocation failed");
        return;
    }

    if (free_before >= 2 &&
        free_after == free_before - 2) {

        log_info("(HEAP TEST) physical frame accounting passed");

    } else {
        log_error("(HEAP TEST) physical frame accounting failed");
    }

    /* Write across the entire expanded allocation. */
    uint8_t *large_bytes = (uint8_t *)large;

    for (uint32_t i = 0; i < 8192; i++) {
        large_bytes[i] = (uint8_t)(i & 0xFF);
    }

    memory_test_passed = 1;

    for (uint32_t i = 0; i < 8192; i++) {
        if (large_bytes[i] != (uint8_t)(i & 0xFF)) {
            memory_test_passed = 0;
            break;
        }
    }

    if (memory_test_passed) {
        log_info("(HEAP TEST) expansion read/write passed");
    } else {
        log_error("(HEAP TEST) expansion read/write failed");

        kfree(large);
        return;
    }

    if (heap_validate() != 0) {
        log_error("(HEAP TEST) integrity after expansion failed");

        kfree(large);
        return;
    }

    log_info("(HEAP TEST) integrity after expansion passed");

    if (kfree(large) == 0) {
        log_info("(HEAP TEST) expanded allocation free passed");
    } else {
        log_error("(HEAP TEST) expanded allocation free failed");
        return;
    }

    large = 0;

    /* -----------------------------------------------------
       8. REPEATED ALLOCATION/FREE STRESS TEST
       ----------------------------------------------------- */

    void *stress_blocks[8] = {0};

    const uint32_t stress_sizes[8] = {
        32, 64, 96, 128, 256, 512, 1024, 2048
    };

    const uint8_t stress_patterns[8] = {
        0x10, 0x21, 0x32, 0x43,
        0x54, 0x65, 0x76, 0x87
    };

    int stress_passed = 1;

    /* Allocate blocks of different sizes. */
    for (uint32_t i = 0; i < 8; i++) {

        stress_blocks[i] = kmalloc(stress_sizes[i]);

        if (stress_blocks[i] == 0) {
            stress_passed = 0;
            break;
        }

        uint8_t *bytes = (uint8_t *)stress_blocks[i];

        for (uint32_t j = 0; j < stress_sizes[i]; j++) {
            bytes[j] = stress_patterns[i];
        }
    }

    if (!stress_passed) {
        log_error("(HEAP TEST) stress allocation failed");

        for (uint32_t i = 0; i < 8; i++) {
            if (stress_blocks[i] != 0) {
                kfree(stress_blocks[i]);
            }
        }

        return;
    }

    /* Verify every allocation still contains its own data. */
    for (uint32_t i = 0; i < 8; i++) {

        uint8_t *bytes = (uint8_t *)stress_blocks[i];

        for (uint32_t j = 0; j < stress_sizes[i]; j++) {
            if (bytes[j] != stress_patterns[i]) {
                stress_passed = 0;
                break;
            }
        }

        if (!stress_passed) {
            break;
        }
    }

    if (!stress_passed) {
        log_error("(HEAP TEST) stress read/write failed");
    } else {
        log_info("(HEAP TEST) stress read/write passed");
    }

    /*
     * Free in a deliberately non-sequential order.
     * This exercises different coalescing situations.
     */
    const uint32_t free_order[8] = {
        3, 1, 5, 0, 7, 2, 6, 4
    };

    for (uint32_t i = 0; i < 8; i++) {

        uint32_t index = free_order[i];

        if (kfree(stress_blocks[index]) != 0) {
            stress_passed = 0;
            log_error("(HEAP TEST) stress free failed");
            break;
        }

        stress_blocks[index] = 0;

        if (heap_validate() != 0) {
            stress_passed = 0;
            log_error("(HEAP TEST) stress integrity failed");
            break;
        }
    }

    /* Clean up any allocations remaining after a failed test. */
    for (uint32_t i = 0; i < 8; i++) {
        if (stress_blocks[i] != 0) {
            kfree(stress_blocks[i]);
            stress_blocks[i] = 0;
        }
    }

    if (!stress_passed) {
        return;
    }

    log_info("(HEAP TEST) stress allocation/free passed");

    /* -----------------------------------------------------
       9. FINAL HEAP INTEGRITY
       ----------------------------------------------------- */

    if (heap_validate() == 0) {
        log_info("(HEAP TEST) final integrity passed");
    } else {
        log_error("(HEAP TEST) final integrity failed");
        return;
    }


    /* -----------------------------------------------------
       10. HEAP STATISTICS
       ----------------------------------------------------- */

    heap_stats_t stats;

    /* NULL output pointer must be rejected. */
    if (heap_get_stats(0) == -1) {
        log_info("(HEAP TEST) NULL statistics pointer rejection passed");
    } else {
        log_error("(HEAP TEST) NULL statistics pointer rejection failed");
        return;
    }

    if (heap_get_stats(&stats) != 0) {
        log_error("(HEAP TEST) statistics retrieval failed");
        return;
    }

    /* Display the measured heap statistics. */
    log_info("(HEAP TEST) heap statistics:");

    log_u32("Heap capacity (bytes): ", stats.capacity);
    log_u32("Allocated payload (bytes): ", stats.allocated_bytes);
    log_u32("Free payload (bytes): ", stats.free_bytes);
    log_u32("Largest free block (bytes): ", stats.largest_free_block);

    /* Check that the reported values are consistent. */
    if (stats.capacity == 0 ||
        stats.allocated_bytes + stats.free_bytes > stats.capacity ||
        stats.largest_free_block > stats.free_bytes) {

        log_error("(HEAP TEST) statistics consistency failed");
        return;
    }

    log_info("(HEAP TEST) statistics consistency passed");

    log_info("(HEAP TEST) all heap diagnostics completed");
}


/* ---------------------------------------------------------
   SCHEDULER TASK LIFECYCLE DIAGNOSTICS
   --------------------------------------------------------- */

static uint32_t scheduler_test_worker_id = 0;
static uint32_t scheduler_test_monitor_id = 0;

static volatile uint32_t scheduler_test_worker_runs = 0;
static volatile int scheduler_test_saw_terminated = 0;

/*
 * Diagnostic result:
 *
 *  0 = Running
 *  1 = Passed
 * -1 = Failed
 */
static volatile int scheduler_test_result = 0;


/*
 * Worker task:
 * Runs once, records execution, then returns.
 */
static void scheduler_test_worker(void)
{
    scheduler_test_worker_runs++;

    log_info("(SCHEDULER TEST) worker executed");
}


/*
 * Monitor task:
 * Observes worker termination and reclamation.
 */
static void scheduler_test_monitor(void)
{
    uint32_t start_tick = pit_get_ticks();

    const uint32_t timeout_ticks = 500u;

    for (;;) {

        task_state_t state =
            scheduler_get_task_state(scheduler_test_worker_id);

        if (state == TASK_TERMINATED) {
            scheduler_test_saw_terminated = 1;
        }

        if (state == TASK_UNUSED) {

            if (scheduler_test_saw_terminated &&
                scheduler_test_worker_runs == 1) {

                log_info(
                    "(SCHEDULER TEST) worker termination passed"
                );

                log_info(
                    "(SCHEDULER TEST) worker reclamation passed"
                );

                scheduler_test_result = 1;

            } else {

                log_error(
                    "(SCHEDULER TEST) worker lifecycle failed"
                );

                scheduler_test_result = -1;
            }

            return;
        }

        if ((uint32_t)(pit_get_ticks() - start_tick)
                >= timeout_ticks) {

            log_error(
                "(SCHEDULER TEST) worker lifecycle timeout"
            );

            scheduler_test_result = -1;

            return;
        }

        scheduler_yield();
    }
}

/*
 * Verify scheduler task-capacity configuration.
 *
 * Returns 0 on success and -1 on failure.
 */
static int scheduler_test_capacity(void)
{
    log_info("(SCHEDULER TEST) starting capacity tests");

    /* Verify the initial scheduler state. */
    if (scheduler_get_task_limit() != DEFAULT_TASK_LIMIT ||
        scheduler_get_task_count() != 0) {

        log_error("(SCHEDULER TEST) initial capacity failed");
        return -1;
    }

    log_info("(SCHEDULER TEST) default capacity passed");

    /* Zero must never be a valid task limit. */
    if (scheduler_set_task_limit(0) == 0) {
        log_error("(SCHEDULER TEST) zero limit rejection failed");
        return -1;
    }

    /* Reject values above the compiled maximum. */
    if (scheduler_set_task_limit(MAX_TASK_SLOTS + 1u) == 0) {
        log_error("(SCHEDULER TEST) maximum limit rejection failed");
        return -1;
    }

    log_info("(SCHEDULER TEST) invalid limits rejected");

    /* Test increasing capacity. */
    if (scheduler_set_task_limit(5) != 0) {
        log_error("(SCHEDULER TEST) capacity increase failed");
        return -1;
    }

    if (scheduler_get_task_limit() != 5) {
        log_error("(SCHEDULER TEST) capacity increase verification failed");
        return -1;
    }

    log_info("(SCHEDULER TEST) capacity increase passed");

    /* Restore the default limit. */
    if (scheduler_set_task_limit(DEFAULT_TASK_LIMIT) != 0) {
        log_error("(SCHEDULER TEST) capacity decrease failed");
        return -1;
    }

    log_info("(SCHEDULER TEST) capacity decrease passed");

    return 0;
}

/*
 * Called by kernel_main() before interrupts are enabled.
 * Registers the worker and monitor tasks.
 */
/*
 * Called by kernel_main() before interrupts are enabled.
 * Tests capacity, then registers lifecycle tasks.
 */
void diagnostics_scheduler(void)
{
    scheduler_test_worker_runs = 0;
    scheduler_test_saw_terminated = 0;

    scheduler_test_worker_id = 0;
    scheduler_test_monitor_id = 0;

    scheduler_test_result = 0;

    log_info("(SCHEDULER TEST) starting scheduler diagnostics");

    /* First verify configurable task capacity. */
    if (scheduler_test_capacity() != 0) {
        scheduler_test_result = -1;
        return;
    }

    /* Register the worker. */
    int worker_id = scheduler_add_task(
        scheduler_test_worker
    );

    if (worker_id <= 0) {
        log_error("(SCHEDULER TEST) worker creation failed");
        scheduler_test_result = -1;
        return;
    }

    scheduler_test_worker_id = (uint32_t)worker_id;

    /* Register the monitor. */
    int monitor_id = scheduler_add_task(
        scheduler_test_monitor
    );

    if (monitor_id <= 0) {
        log_error("(SCHEDULER TEST) monitor creation failed");
        scheduler_test_result = -1;
        return;
    }

    scheduler_test_monitor_id = (uint32_t)monitor_id;

    log_info("(SCHEDULER TEST) worker and monitor created");

    /* Two ordinary task slots should now be occupied. */
    if (scheduler_get_task_count() != 2) {
        log_error("(SCHEDULER TEST) task count verification failed");
        scheduler_test_result = -1;
        return;
    }

    /* A limit below the occupied count must be rejected. */
    if (scheduler_set_task_limit(1) == 0) {
        log_error("(SCHEDULER TEST) occupied capacity rejection failed");
        scheduler_test_result = -1;
        return;
    }

    /* The failed request must not change the existing limit. */
    if (scheduler_get_task_limit() != DEFAULT_TASK_LIMIT) {
        log_error("(SCHEDULER TEST) capacity integrity failed");
        scheduler_test_result = -1;
        return;
    }

    log_info("(SCHEDULER TEST) occupied capacity protection passed");
}

/*
 * Read the current scheduler diagnostic result.
 *
 *  0 = Still running
 *  1 = Passed
 * -1 = Failed
 */
int diagnostics_scheduler_complete(void)
{
    if (scheduler_test_worker_id == 0 ||
        scheduler_test_monitor_id == 0) {

        return -1;
    }

    return scheduler_test_result;
}

/* Decode an Intel memory-type encoding. */
static const char *diagnostics_memory_type_name(uint32_t type)
{
    switch (type) {
        case 0:
            return "UC (Uncacheable)";

        case 1:
            return "WC (Write Combining)";

        case 4:
            return "WT (Write Through)";

        case 5:
            return "WP (Write Protected)";

        case 6:
            return "WB (Write Back)";

        case 7:
            return "UC- (Uncacheable Minus)";

        default:
            return "Reserved memory type";
    }
}

/*
 * Validate an MTRR memory type.
 */
static int diagnostics_mtrr_type_valid(uint32_t type)
{
    switch (type) {
        case 0:
        case 1:
        case 4:
        case 5:
        case 6:
        case 7:
            return 1;

        default:
            return 0;
    }
}

/*
 * Calculate and validate a variable MTRR range.
 *
 * MTRR ranges are power-of-two sized and aligned
 * to their own size.
 */
static int diagnostics_mtrr_range(
    uint64_t base_value,
    uint64_t mask_value,
    uint64_t physical_mask,
    uint64_t physical_limit,
    uint64_t *range_base,
    uint64_t *range_end,
    uint32_t *memory_type
)
{
    if (range_base == NULL ||
        range_end == NULL ||
        memory_type == NULL) {
        return -1;
    }

    /* Bit 11 indicates whether the range is enabled. */
    if (!(mask_value & (1ULL << 11))) {
        return -1;
    }

    uint32_t type = (uint32_t)(base_value & 0xFFu);

    if (!diagnostics_mtrr_type_valid(type)) {
        return -1;
    }

    uint64_t base_address =
        base_value & physical_mask;

    uint64_t mask_address =
        mask_value & physical_mask;

    /*
     * The inverted mask determines the range size.
     * MTRR addresses begin at 4 KiB boundaries.
     */
    uint64_t range_size =
        ((~mask_address) & physical_mask) + PAGE_SIZE;

    if (range_size < PAGE_SIZE ||
        (range_size & (range_size - 1u)) != 0) {
        return -1;
    }

    /*
     * Confirm the mask describes a contiguous range.
     */
    uint64_t expected_mask =
        physical_mask & ~(range_size - 1u);

    if (mask_address != expected_mask) {
        return -1;
    }

    /* The base must be aligned to the range size. */
    if ((base_address & (range_size - 1u)) != 0) {
        return -1;
    }

    uint64_t end_address =
        base_address + range_size;

    if (end_address > physical_limit ||
        end_address <= base_address) {
        return -1;
    }

    *range_base = base_address;
    *range_end = end_address;
    *memory_type = type;

    return 0;
}

/*
 * Report the intersection between an MTRR range
 * and a PCI BAR.
 */
static void diagnostics_bar_overlap(
    const char *name,
    uint64_t bar_base,
    uint64_t bar_size,
    uint64_t range_base,
    uint64_t range_end
)
{
    uint64_t bar_end = bar_base + bar_size;

    log_info(name);
    log_hex64("(BAR) base: ", bar_base);
    log_hex64("(BAR) end: ", bar_end);

    uint64_t overlap_start =
        range_base > bar_base ? range_base : bar_base;

    uint64_t overlap_end =
        range_end < bar_end ? range_end : bar_end;

    if (overlap_start >= overlap_end) {
        log_info("(MTRR) no intersection with this BAR");
        return;
    }

    log_info("(MTRR) intersects this BAR");
    log_hex64("(MTRR) intersection start: ", overlap_start);
    log_hex64("(MTRR) intersection end: ", overlap_end);
    log_hex64(
        "(MTRR) intersection size: ",
        overlap_end - overlap_start
    );
}


/*
 * Inspect PAT, MTRRs, physical address width,
 * and Intel GPU PCI BAR ranges.
 *
 * This diagnostic performs read-only inspection.
 */
void diagnostics_cpu_memory_types(void)
{
    uint32_t low;
    uint32_t high;

    log_info("(CPU MEMORY) inspecting memory-type configuration");

    /*
     * Determine the physical address width.
     */
    uint8_t physical_width = 0;

    if (cpu_get_physical_address_width(&physical_width) != 0) {
        log_error("(CPU MEMORY) physical address width unavailable");
        return;
    }

    log_u32("(CPU MEMORY) physical address width: ", physical_width);

    uint64_t physical_limit = 1ULL << physical_width;

    uint64_t physical_mask =
        (physical_limit - 1u) & ~((uint64_t)PAGE_SIZE - 1u);

    log_hex64("(CPU MEMORY) physical address limit: ", physical_limit);
    log_hex64("(CPU MEMORY) physical address mask: ", physical_mask);

    /*
     * Inspect PAT: IA32_PAT, MSR 0x277.
     */
    if (cpu_supports_pat()) {

        cpu_read_msr(0x277u, &low, &high);

        uint64_t pat_value =
            ((uint64_t)high << 32) | low;

        log_info("(PAT) supported");
        log_hex64("(PAT) IA32_PAT: ", pat_value);

        for (uint32_t i = 0; i < 8; i++) {

            uint32_t entry =
                (uint32_t)((pat_value >> (i * 8)) & 0xFFu);

            uint32_t memory_type = entry & 0x07u;

            log_u32("(PAT) entry index: ", i);
            log_hex32("(PAT) entry value: ", entry);
            log_info(diagnostics_memory_type_name(memory_type));
        }

    } else {

        log_warning("(PAT) not supported");
    }

    /*
     * Inspect MTRR capability.
     */
    if (!cpu_supports_mtrr()) {
        log_warning("(MTRR) not supported");
        log_info("(CPU MEMORY) inspection completed");
        return;
    }

    cpu_read_msr(0xFEu, &low, &high);

    uint64_t mtrr_cap =
        ((uint64_t)high << 32) | low;

    uint32_t variable_count =
        (uint32_t)(mtrr_cap & 0xFFu);

    log_info("(MTRR) supported");
    log_hex64("(MTRR) IA32_MTRRCAP: ", mtrr_cap);

    log_u32("(MTRR) variable range count: ", variable_count);
    log_u32("(MTRR) fixed ranges supported: ", (low >> 8) & 1u);
    log_u32("(MTRR) write combining supported: ", (low >> 10) & 1u);

    /*
     * Preserve the default type independently.
     * Do not reuse low after reading variable masks.
     */
    uint32_t default_low;
    uint32_t default_high;

    cpu_read_msr(0x2FFu, &default_low, &default_high);

    uint64_t default_type =
        ((uint64_t)default_high << 32) | default_low;

    log_hex64("(MTRR) IA32_MTRR_DEF_TYPE: ", default_type);

    uint32_t default_memory_type =
        default_low & 0xFFu;

    log_info("(MTRR) default memory type:");
    log_info(diagnostics_memory_type_name(default_memory_type));

    log_u32(
        "(MTRR) fixed ranges enabled: ",
        (default_low >> 10) & 1u
    );

    log_u32(
        "(MTRR) MTRRs globally enabled: ",
        (default_low >> 11) & 1u
    );

    if (!(default_low & (1u << 11))) {
        log_warning(
            "(MTRR) globally disabled; variable ranges are not active"
        );
    }

    /*
     * Find the Intel GPU.
     */
    pci_device_t gpu;
    pci_bar_t bar0;
    pci_bar_t bar2;

    int gpu_found =
        pci_find_device(0x8086u, 0x5917u, &gpu) == 0;

    int bar0_valid = 0;
    int bar2_valid = 0;

    if (gpu_found) {

        log_info("(GPU) Intel UHD Graphics 620 found");

        log_u32("(GPU) PCI bus: ", gpu.bus);
        log_u32("(GPU) PCI device: ", gpu.device);
        log_u32("(GPU) PCI function: ", gpu.function);

        if (pci_read_bar(&gpu, 0, &bar0) == 0 &&
            !bar0.is_io) {

            bar0_valid = 1;

            log_hex64("(GPU) BAR0 base: ", bar0.base);
            log_u32("(GPU) BAR0 prefetchable: ", bar0.prefetchable);
        }

        if (pci_read_bar(&gpu, 2, &bar2) == 0 &&
            !bar2.is_io) {

            bar2_valid = 1;

            log_hex64("(GPU) BAR2 base: ", bar2.base);
            log_u32("(GPU) BAR2 prefetchable: ", bar2.prefetchable);
        }

    } else {

        log_warning("(GPU) Intel device 8086:5917 not found");
    }

    /*
     * Inspect variable MTRR ranges.
     */
    log_info("(MTRR) inspecting variable ranges");

    for (uint32_t i = 0; i < variable_count; i++) {

        uint32_t base_msr = 0x200u + (i * 2u);
        uint32_t mask_msr = base_msr + 1u;

        uint32_t base_low;
        uint32_t base_high;
        uint32_t mask_low;
        uint32_t mask_high;

        cpu_read_msr(base_msr, &base_low, &base_high);
        cpu_read_msr(mask_msr, &mask_low, &mask_high);

        uint64_t base_value =
            ((uint64_t)base_high << 32) | base_low;

        uint64_t mask_value =
            ((uint64_t)mask_high << 32) | mask_low;

        log_u32("(MTRR) variable range: ", i);
        log_hex64("(MTRR) base register: ", base_value);
        log_hex64("(MTRR) mask register: ", mask_value);

        if (!(mask_low & (1u << 11))) {
            log_info("(MTRR) range disabled");
            continue;
        }

        uint64_t range_base;
        uint64_t range_end;
        uint32_t memory_type;

        if (diagnostics_mtrr_range(
                base_value,
                mask_value,
                physical_mask,
                physical_limit,
                &range_base,
                &range_end,
                &memory_type
            ) != 0) {

            log_warning("(MTRR) invalid or unsupported range encoding");
            continue;
        }

        log_info("(MTRR) range enabled");
        log_info(diagnostics_memory_type_name(memory_type));

        log_hex64("(MTRR) range start: ", range_base);
        log_hex64("(MTRR) range end: ", range_end);
        log_hex64("(MTRR) range size: ", range_end - range_base);

        /*
         * These BAR sizes are based on the previously
         * observed Linux PCI inspection of this X280.
         * The PCI decoder does not discover BAR sizes.
         */
        if (bar0_valid) {

            if (bar0.base == 0xEB000000ULL) {

                diagnostics_bar_overlap(
                    "(GPU) checking BAR0 (known size: 16 MiB)",
                    bar0.base,
                    16ULL * 1024ULL * 1024ULL,
                    range_base,
                    range_end
                );

            } else {
                log_warning(
                    "(GPU) BAR0 base differs from the observed X280 configuration; skipping size-based comparison"
                );
            }
        }

        if (bar2_valid) {

            if (bar2.base == 0xA0000000ULL) {

                diagnostics_bar_overlap(
                    "(GPU) checking BAR2 (known size: 256 MiB)",
                    bar2.base,
                    256ULL * 1024ULL * 1024ULL,
                    range_base,
                    range_end
                );

            } else {
                log_warning(
                    "(GPU) BAR2 base differs from the observed X280 configuration; skipping size-based comparison"
                );
            }
        }
    }

    log_info("(CPU MEMORY) inspection completed");
}

/*
 * Test the Intel GPU BAR0 MMIO mapping.
 *
 * This diagnostic only maps and inspects page tables.
 * It does not access GPU registers.
 */
void diagnostics_mmio(void)
{
    const uint16_t intel_vendor_id = 0x8086u;
    const uint16_t gpu_device_id = 0x5917u;

    const uint64_t expected_bar0 = 0xEB000000ULL;
    const uint32_t mmio_virtual_base = 0xE0000000u;
    const uint32_t mmio_size = 16u * 1024u * 1024u;

    const uint32_t required_flags =
        PAGE_PRESENT |
        PAGE_WRITABLE |
        PAGE_CACHE_DISABLE |
        PAGE_WRITE_THROUGH;

    pci_device_t gpu;
    pci_bar_t bar0;

    uint32_t mapped_address = 0;

    log_info("(MMIO) starting Intel GPU mapping test");

    /*
     * Locate the expected Intel GPU.
     */
    if (pci_find_device(
            intel_vendor_id,
            gpu_device_id,
            &gpu
        ) != 0) {

        log_error("(MMIO) Intel GPU not found");
        return;
    }

    /*
     * Decode BAR0.
     */
    if (pci_read_bar(&gpu, 0, &bar0) != 0) {
        log_error("(MMIO) BAR0 decoding failed");
        return;
    }

    if (bar0.is_io ||
        bar0.base == 0 ||
        bar0.base != expected_bar0 ||
        bar0.is_64bit == 0 ||
        bar0.prefetchable != 0) {

        log_error("(MMIO) BAR0 does not match expected X280 configuration");
        return;
    }

    /*
     * Validate the physical address range.
     *
     * The known BAR size comes from the observed
     * X280 hardware configuration, not PCI BAR probing.
     */
    if (bar0.base > 0x100000000ULL - mmio_size) {
        log_error("(MMIO) BAR0 exceeds 32-bit physical address space");
        return;
    }

    log_hex32("(MMIO) BAR0 physical base: ",
              (uint32_t)bar0.base);

    log_hex32("(MMIO) virtual base: ",
              mmio_virtual_base);

    log_u32("(MMIO) mapping size: ", mmio_size);

    /*
     * Map BAR0 into the dedicated virtual MMIO window.
     */
    if (paging_map_mmio(
            mmio_virtual_base,
            (uint32_t)bar0.base,
            mmio_size,
            &mapped_address
        ) != 0) {

        log_error("(MMIO) BAR0 mapping failed");
        return;
    }

    if (mapped_address != mmio_virtual_base) {
        log_error("(MMIO) unexpected mapped virtual address");

        if (paging_unmap_mmio(
                mapped_address,
                mmio_size
            ) != 0) {

            log_error("(MMIO) cleanup failed");
        }

        return;
    }

    log_info("(MMIO) BAR0 mapping created");

    /*
     * Verify physical translations at three locations.
     */
    const uint32_t test_offsets[] = {
        0,
        mmio_size / 2u,
        mmio_size - PAGE_SIZE
    };

    int verification_passed = 1;

    for (uint32_t i = 0; i < 3; i++) {

        uint32_t virtual_address =
            mapped_address + test_offsets[i];

        uint32_t expected_physical =
            (uint32_t)bar0.base + test_offsets[i];

        uint32_t translated_physical = 0;
        uint32_t flags = 0;

        if (paging_get_physical_address(
                virtual_address,
                &translated_physical
            ) != 0) {

            verification_passed = 0;
            break;
        }

        if (paging_get_page_flags(
                virtual_address,
                &flags
            ) != 0) {

            verification_passed = 0;
            break;
        }

        if (translated_physical != expected_physical ||
            (flags & required_flags) != required_flags) {

            verification_passed = 0;
            break;
        }
    }

    if (verification_passed) {
        log_info("(MMIO) physical translation tests passed");
        log_info("(MMIO) page permission and cache flag tests passed");
    } else {
        log_error("(MMIO) mapping verification failed");
    }

    /*
     * Always attempt to remove the registered mapping.
     */
    if (paging_unmap_mmio(
            mapped_address,
            mmio_size
        ) != 0) {

        log_error("(MMIO) BAR0 unmapping failed");
        return;
    }

    log_info("(MMIO) BAR0 mapping removed");

    /*
     * Confirm that the first virtual address is no longer mapped.
     */
    uint32_t translated_after_unmap = 0;

    if (paging_get_physical_address(
            mapped_address,
            &translated_after_unmap
        ) == 0) {

        log_error("(MMIO) virtual mapping still exists after unmap");
        return;
    }

    log_info("(MMIO) unmapped address verification passed");

    if (verification_passed) {
        log_info("(MMIO) all mapping tests passed");
    } else {
        log_error("(MMIO) diagnostic completed with failures");
    }
}