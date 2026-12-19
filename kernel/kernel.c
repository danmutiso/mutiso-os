#include <stdint.h>
#include "../boot/multiboot.h"
#include "../drivers/framebuffer.h"
#include "../drivers/console.h"
#include "terminal.h"
#include "../assets/mutiso_logo.h"
#include "../assets/mutiso_logo_64.h"
#include "../drivers/vga.h"
#include "../interrupts/pic.h"
#include "../interrupts/idt.h"
#include "../interrupts/gdt.h"
#include "../interrupts/pit.h"
#include "../drivers/i8042.h"
#include "scheduler.h"
#include "../memory/pmm.h"
#include "dashboard.h"
#include "../memory/paging.h"
#include "../memory/cpu.h"

int paging_status = -1;
static volatile int expected_page_fault = 0;
static volatile int page_fault_test_passed = 0;
extern void page_fault_test_recovery(void);
extern int test_protected_write(uint32_t address);
extern void test_protected_write_fault_instruction(void);

/* Log a PMM frame count without requiring printf. */
static void log_pmm_frames(const char *label, uint32_t frames) {

    char message[64];
    char digits[10];

    uint32_t digit_count = 0;
    uint32_t position = 0;

    /* Copy the label. */
    while(*label && position < sizeof(message) - 1) {
        message[position++] = *label++;
    }

    /* Convert the frame count into decimal digits. */
    do {
        digits[digit_count++] = '0' + (frames % 10);
        frames /= 10;
    } while(frames > 0);

    /* Append the digits in the correct order. */
    while(digit_count > 0 && position < sizeof(message) - 1) {
        message[position++] = digits[--digit_count];
    }

    /* Append the unit. */
    const char *unit = " frames";

    while(*unit && position < sizeof(message) - 1) {
        message[position++] = *unit++;
    }

    message[position] = '\0';
    console_log(message);
}

static void format_memory_mib(uint32_t frames, char *buffer) {

    /* One MiB contains 256 physical frames of 4 KiB each. */
    uint32_t whole_mib = frames / 256;
    uint32_t decimal = ((frames % 256) * 10) / 256;

    char digits[10];
    uint32_t digit_count = 0;
    uint32_t position = 0;

    /* Convert the whole-number portion into decimal digits. */
    do {
        digits[digit_count++] = '0' + (whole_mib % 10);
        whole_mib /= 10;
    } while(whole_mib > 0);

    /* Copy digits into the output buffer in the correct order. */
    while(digit_count > 0) {
        buffer[position++] = digits[--digit_count];
    }

    /* Append one decimal place. */
    buffer[position++] = '.';
    buffer[position++] = '0' + decimal;

    /* Append the memory unit. */
    const char *unit = " MiB";

    while(*unit) {
        buffer[position++] = *unit++;
    }

    buffer[position] = '\0';
}

static void format_frame_count(uint32_t frames, char *buffer) {

    char digits[10];
    uint32_t digit_count = 0;
    uint32_t position = 0;

    do {
        digits[digit_count++] = '0' + (frames % 10);
        frames /= 10;
    } while(frames > 0);

    while(digit_count > 0) {
        buffer[position++] = digits[--digit_count];
    }

    const char *unit = " FR";

    while(*unit) {
        buffer[position++] = *unit++;
    }

    buffer[position] = '\0';
}

static void format_uptime(char *buffer) {

    uint32_t hours = pit_get_hours();
    uint32_t minutes = pit_get_minutes();
    uint32_t seconds = pit_get_seconds();

    char digits[10];
    uint32_t digit_count = 0;
    uint32_t position = 0;

    /* Convert hours into decimal digits. */
    do {
        digits[digit_count++] = '0' + (hours % 10);
        hours /= 10;
    } while(hours > 0);

    /* Ensure hours have at least two digits. */
    if(digit_count < 2)
        digits[digit_count++] = '0';

    /* Copy hours in the correct order. */
    while(digit_count > 0)
        buffer[position++] = digits[--digit_count];

    buffer[position++] = ':';

    /* Append minutes. */
    buffer[position++] = '0' + (minutes / 10);
    buffer[position++] = '0' + (minutes % 10);

    buffer[position++] = ':';

    /* Append seconds. */
    buffer[position++] = '0' + (seconds / 10);
    buffer[position++] = '0' + (seconds % 10);

    buffer[position] = '\0';
}

static void draw_system_dashboard(int pmm_status) {

    char available_memory[16];
    char free_memory[16];

    char available_frames[16];
    char free_frames[16];

    char uptime[16];

    /* Read actual PMM statistics. */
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

static void draw_terminal_header(void) {

    /* Operating system identity */
    framebuffer_draw_string(
        120, 24, "MUTISO OS", 220, 220, 220
    );

    /* Version and architecture */
    framebuffer_draw_string(
        120, 48, "Version 0.1 | i686 | 32-bit",
        170, 170, 170
    );

    /* Kernel status */
    framebuffer_draw_string(
        120, 72, "KERNEL READY", 120, 190, 130
    );

    /* Horizontal separator */
    framebuffer_fill_rect(
        32, 100, framebuffer.width - 64, 1,
        90, 90, 90
    );
}


static void test_paging_lifecycle(void){

    const uint32_t test_virtual_address = 0x40000000u;
    const uint32_t test_offset = 0x123u;

    uint32_t free_before = pmm_get_free_frames();

    /* Allocate a physical frame for the test. */
    uint32_t test_physical_address = pmm_alloc_frame();

    if (test_physical_address == 0) {
        console_log("(PAGING TEST) physical allocation failed");
        return;
    }

    /* Map the physical frame into our temporary virtual address. */
    if (paging_map_page(test_virtual_address,
                        test_physical_address,
                        PAGE_WRITABLE) != 0) {

        console_log("(PAGING TEST) mapping failed");
        pmm_free_frame(test_physical_address);
        return;
    }

    console_log("(PAGING TEST) mapping passed");

    /* Verify virtual-to-physical translation, including the offset. */
    uint32_t translated_address = 0;

    if (paging_get_physical_address(
            test_virtual_address + test_offset,
            &translated_address) == 0 &&
        translated_address == test_physical_address + test_offset) {

        console_log("(PAGING TEST) translation passed");

    } else {
        console_log("(PAGING TEST) translation failed");
    }

    /* Remove the temporary mapping. */
    if (paging_unmap_page(test_virtual_address) != 0) {
        console_log("(PAGING TEST) unmapping failed");

        /* Keep the physical frame allocated if unmapping failed. */
        return;
    }

    console_log("(PAGING TEST) unmapping passed");

    /* Verify that the virtual address is no longer mapped. */
    if (paging_get_physical_address(
            test_virtual_address,
            &translated_address) != 0) {

        console_log("(PAGING TEST) unmapped verification passed");

    } else {
        console_log("(PAGING TEST) unmapped verification failed");
    }

    /* Verify that the empty page table was reclaimed. */
    if (pmm_get_free_frames() == free_before - 1) {
        console_log("(PAGING TEST) page table reclamation passed");
    } else {
        console_log("(PAGING TEST) page table reclamation failed");
    }

    /* Release our original physical frame. */
    if (pmm_free_frame(test_physical_address) == 0 &&
        pmm_get_free_frames() == free_before) {

        console_log("(PAGING TEST) physical frame release passed");

    } else {
        console_log("(PAGING TEST) physical frame release failed");
    }
}

static void test_paging_permissions(void){

    const uint32_t test_virtual_address = 0x40000000u;

    uint32_t physical_address = pmm_alloc_frame();

    if (physical_address == 0) {
        console_log("(PERMISSION TEST) allocation failed");
        return;
    }

    uint32_t flags = 0;

    /* Create a supervisor-only read-only mapping. */
    if (paging_map_page(
            test_virtual_address,
            physical_address,
            0) != 0) {

        console_log("(PERMISSION TEST) read-only mapping failed");
        pmm_free_frame(physical_address);
        return;
    }

    console_log("(PERMISSION TEST) read-only mapping passed");

    /* Inspect the actual page-table entry. */
    if (paging_get_page_flags(test_virtual_address, &flags) == 0 &&
        (flags & PAGE_PRESENT) &&
        !(flags & PAGE_WRITABLE) &&
        !(flags & PAGE_USER)) {

        console_log("(PERMISSION TEST) read-only flags passed");

    } else {
        console_log("(PERMISSION TEST) read-only flags failed");
    }

    /* Remove the read-only mapping. */
    if (paging_unmap_page(test_virtual_address) != 0) {
        console_log("(PERMISSION TEST) read-only unmapping failed");
        return;
    }

    /* Create a writable supervisor-only mapping. */
    if (paging_map_page(
            test_virtual_address,
            physical_address,
            PAGE_WRITABLE) != 0) {

        console_log("(PERMISSION TEST) writable mapping failed");
        pmm_free_frame(physical_address);
        return;
    }

    console_log("(PERMISSION TEST) writable mapping passed");

    /* Inspect the writable mapping. */
    if (paging_get_page_flags(test_virtual_address, &flags) == 0 &&
        (flags & PAGE_PRESENT) &&
        (flags & PAGE_WRITABLE) &&
        !(flags & PAGE_USER)) {

        console_log("(PERMISSION TEST) writable flags passed");

    } else {
        console_log("(PERMISSION TEST) writable flags failed");
    }

    /* Remove the writable mapping. */
    if (paging_unmap_page(test_virtual_address) != 0) {
        console_log("(PERMISSION TEST) writable unmapping failed");
        return;
    }

    /* Release the physical frame. */
    if (pmm_free_frame(physical_address) == 0) {
        console_log("(PERMISSION TEST) frame release passed");
    } else {
        console_log("(PERMISSION TEST) frame release failed");
    }
}

static void test_write_protection(void) {

    const uint32_t test_virtual_address = 0x40000000u;

    console_log("(WP TEST) starting kernel write-protection test");

    uint32_t physical_address = pmm_alloc_frame();

    if (physical_address == 0) {
        console_log("(WP TEST) physical allocation failed");
        return;
    }

    /* Map the frame as supervisor-only and read-only. */
    if (paging_map_page(
            test_virtual_address,
            physical_address,
            0) != 0) {

        console_log("(WP TEST) read-only mapping failed");
        pmm_free_frame(physical_address);
        return;
    }

    console_log("(WP TEST) read-only mapping established");
    console_log("(WP TEST) attempting supervisor-mode write");

    /* Expect the deliberate write-protection fault. */
    expected_page_fault = 1;

    int result = test_protected_write(test_virtual_address);

    /* Clear the expectation in case no fault occurred. */
    expected_page_fault = 0;

    if (result == 1 && page_fault_test_passed) {
        console_log("(WP TEST) write protection passed");
        console_log("(WP TEST) fault recovery passed");
    } else {
        console_log("(WP TEST) FAILED: unexpected write result");
    }

    /* Remove the virtual mapping before releasing its frame. */
    if (paging_unmap_page(test_virtual_address) != 0) {
        console_log("(WP TEST) unmapping failed");
        console_log("(WP TEST) physical frame retained for safety");
        return;
    }

    console_log("(WP TEST) unmapping passed");

    /* Release the physical data frame. */
    if (pmm_free_frame(physical_address) != 0) {
        console_log("(WP TEST) physical frame release failed");
        return;
    }

    console_log("(WP TEST) physical frame release passed");
}

static void log_hex_value(const char *label, uint32_t value) {

    static const char hex_digits[] = "0123456789ABCDEF";

    char message[64];
    uint32_t position = 0;

    while (*label && position < sizeof(message) - 9) {
        message[position++] = *label++;
    }

    message[position++] = '0';
    message[position++] = 'x';

    for (int shift = 28; shift >= 0; shift -= 4) {
        message[position++] = hex_digits[(value >> shift) & 0xF];
    }

    message[position] = '\0';

    console_log(message);
}

static void log_page_fault_reason(uint32_t error_code) {

    console_log("Page fault details:");

    console_log((error_code & 1)
        ? " - Protection violation"
        : " - Non-present page");

    console_log((error_code & 2)
        ? " - Write access"
        : " - Read access");

    console_log((error_code & 4)
        ? " - User-mode access"
        : " - Supervisor-mode access");

    if (error_code & 8) {
        console_log(" - Reserved bit violation");
    }

    if (error_code & 16) {
        console_log(" - Instruction fetch");
    }
}

typedef struct {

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

} page_fault_frame_t;

void page_fault_handler(uint32_t error_code, page_fault_frame_t *frame) {

    uint32_t fault_address = cpu_read_cr2();

    /*
     * Recover only from the exact write-protection fault
     * deliberately generated by our test.
     */
    if (expected_page_fault && fault_address == 0x40000000u && error_code == 0x00000003u && (frame->cs & 3u) == 0 && frame->eip == (uint32_t)test_protected_write_fault_instruction) {

        expected_page_fault = 0;
        page_fault_test_passed = 1;

        console_log("(WP TEST) expected protection fault detected");
        console_log("(WP TEST) recovery accepted");

        frame->eip = (uint32_t)page_fault_test_recovery;

        return;
    }

    /* All unexpected faults remain fatal. */
    console_log(" ");
    console_log("========== PAGE FAULT ==========");

    log_hex_value("Faulting virtual address: ", fault_address);
    log_hex_value("Error code: ", error_code);
    log_page_fault_reason(error_code);

    log_hex_value("Saved instruction pointer: ", frame->eip);
    log_hex_value("Saved code segment: ", frame->cs);
    log_hex_value("Saved flags: ", frame->eflags);

    console_log("Unexpected page fault. Kernel halted.");

    __asm__ volatile ("cli" ::: "memory");

    for (;;) {
        __asm__ volatile ("hlt");
    }
}

void kernel_main(uint32_t magic, uint32_t mbi_addr) {

    /* cli stands for clear interrupt flag (if flag) memory means do not move memory operations across this assembly statment in ways that violate the compiler's ordering assumptions */
	__asm__ volatile ("cli" ::: "memory");

    /* check whether the returned mutliboot information has the correct multiboot magic number. if not we put the cpu in a state of halt */
    if (magic != MULTIBOOT_BOOTLOADER_MAGIC) {
        while (1){
            halt_cpu();
        }
    }

    /* mbi here is a pointer to the structure multiboot_info_t while the right hand side means treat the address mbi_addr which is our second argument and contains information pushed into memory from ebx as a pointer to the structure */
    multiboot_info_t *mbi = (multiboot_info_t *)mbi_addr;

    if (framebuffer_init(mbi) != 0) {
        while (1)
            halt_cpu();
    }

    /* Initialize physical memory management. */
    int pmm_status = pmm_init(mbi);

    /* Clear framebuffer */
    framebuffer_fill_rect(0, 0, framebuffer.width, framebuffer.height, 0, 0, 0);

    /* Display boot logo */
    uint32_t logo_x = (framebuffer.width - MUTISO_LOGO_W) / 2;
    uint32_t logo_y = (framebuffer.height - MUTISO_LOGO_H_PX) / 2;
    framebuffer_draw_image(logo_x, logo_y, mutiso_logo, MUTISO_LOGO_W, MUTISO_LOGO_H_PX);

    /* Initialize kernel subsystems */
    init_gdt();
    init_idt();
    pic_remap();

    scheduler_init();
    scheduler_add_task(terminal_task);

    init_pit();

    /* Transition to terminal */
    framebuffer_fill_rect(0, 0, framebuffer.width, framebuffer.height, 0, 0, 0);
    framebuffer_draw_image(32, 16, mutiso_logo_64, MUTISO_LOGO_64_W,MUTISO_LOGO_64_H_PX);

    /* Draw terminal header */
    draw_terminal_header();

    /* Initialize terminal below header */
    console_init();

    /* Initialize the keyboard controller. */
    int keyboard_status = i8042_init();

    /* Display initialization report */
    console_log("(GDT) initialized");

	if(pmm_status == 0){

	    console_log("(PMM) initialized");

	    uint32_t free_before = pmm_get_free_frames();
	    uint32_t used_before = pmm_get_used_frames();

	    /* Allocate one physical frame. */
	    uint32_t allocated_address = pmm_alloc_frame();

	    if(allocated_address != 0){

	        /* Verify allocation changed the counters. */
	        if(pmm_get_free_frames() == free_before - 1 &&
	           pmm_get_used_frames() == used_before + 1){

	            console_log("(PMM) allocation test passed");

	            /* Release the allocated frame. */
	            if(pmm_free_frame(allocated_address) == 0){

	                /* Verify the counters returned to their original values. */
	                if(pmm_get_free_frames() == free_before &&
	                   pmm_get_used_frames() == used_before){

	                    console_log("(PMM) free test passed");

	                } else {
	                    console_log("(PMM) free counter test failed");
	                }

	            } else {
	                console_log("(PMM) free operation failed");
	            }

	        } else {
	            console_log("(PMM) allocation counter test failed");
	        }

	    } else {
	        console_log("(PMM) allocation failed");
	    }

	    log_pmm_frames("(PMM) tracked:", pmm_get_total_frames());
	    log_pmm_frames("(PMM) available:", pmm_get_available_frames());
	    log_pmm_frames("(PMM) used:", pmm_get_used_frames());
	    log_pmm_frames("(PMM) free:", pmm_get_free_frames());

	} else {
	    console_log("(PMM) initialization failed");
	}

    console_log("(PIC) initialized");
    console_log("(IDT) initialized");
    console_log("(SCH) initialized");
    console_log("(PIT) initialized");
    if (keyboard_status == I8042_OK) {
        console_log("(DRV) i8042 controller initialized");
    } else {
        console_log("(DRV) i8042 controller initialization failed");
    }

	/* Initialize and activate virtual memory paging. */
	if (pmm_status == 0) {

	    if (paging_init() == 0) {
	        paging_status = paging_enable();
	    }

	    if (paging_status == 0) {
	        test_paging_lifecycle();
	        test_paging_permissions();
	    }
	}

	/* Report paging initialization status. */
	if (paging_status == 0) {
	    console_log("(PAGING) enabled");
	} else if (pmm_status != 0) {
	    console_log("(PAGING) skipped: PMM unavailable");
	} else {
	    console_log("(PAGING) initialization failed");
	}

	/* Draw system dashboard after paging activation. */
	draw_system_dashboard(pmm_status);

	if (paging_status == 0) {
	    test_write_protection();
	}

	/* enable interrupts */
	console_log("(ITR) Enabling interrupts");
    enable_interrupts();

    while (1) {
        halt_cpu();
    }
}
