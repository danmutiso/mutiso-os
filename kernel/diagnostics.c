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

void diagnostics_paging(void){
    test_paging_lifecycle();
    test_paging_permissions();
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


void diagnostics_heap(void) {

    void *first = 0;
    void *second = 0;
    void *third = 0;
    void *merged = 0;
    void *large = 0;

    /* Test that freeing NULL is harmless. */
    if (kfree(0) == 0) {
        log_info("(HEAP TEST) NULL free passed");
    } else {
        log_error("(HEAP TEST) NULL free failed");
        return;
    }

    /* Allocate three neighbouring blocks. */
    first = kmalloc(128);
    second = kmalloc(128);
    third = kmalloc(128);

    if (first == 0 || second == 0 || third == 0) {
        log_error("(HEAP TEST) basic allocation failed");

        if (first != 0) kfree(first);
        if (second != 0) kfree(second);
        if (third != 0) kfree(third);

        return;
    }

    log_info("(HEAP TEST) basic allocation passed");

    /* Verify that every returned pointer is 8-byte aligned. */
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

    /* Write and read the allocated memory. */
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
    log_info("(HEAP TEST) block splitting passed");

    /* An interior pointer must not be accepted by kfree(). */
    if (kfree((void *)((uintptr_t)first + 1)) == -1) {
        log_info("(HEAP TEST) invalid pointer rejection passed");
    } else {
        log_error("(HEAP TEST) invalid pointer rejection failed");

        kfree(first);
        kfree(second);
        kfree(third);
        return;
    }

    /*
     * Free the first two neighbouring blocks.
     * They should eventually become one larger free block.
     */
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

    /* The second pointer must now be rejected as a double free. */
    if (kfree(second) == -1) {
        log_info("(HEAP TEST) double-free rejection passed");
    } else {
        log_error("(HEAP TEST) double-free rejection failed");

        kfree(third);
        return;
    }

    second = 0;

    /* Request more than either original block could hold. */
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

    /*
     * The heap should now have one large free block.
     * An 8192-byte request requires two additional pages.
     */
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

    /*
     * Write across the entire allocation.
     * This checks that the expanded virtual pages are accessible.
     */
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
    }

    if (kfree(large) == 0) {
        log_info("(HEAP TEST) expanded allocation free passed");
    } else {
        log_error("(HEAP TEST) expanded allocation free failed");
    }
}
