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
#include "diagnostics.h"
#include "../drivers/log.h"
#include "../memory/heap.h"
#include "../tasks/task_manager.h"
#include "../tasks/tasks.h"
#include "../drivers/pci/pci.h"
#include "../drivers/intel/intel_backlight.h"
#include "../mission/mission_display.h"

int paging_status = -1;
int heap_status = -1;
static int keyboard_status = -1;

static void draw_terminal_header(void) {

    /* Operating system identity */
    framebuffer_draw_string(
        120, 24, "MUTISO GROUND CONTROL STATION", 220, 220, 220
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

/*
 * Discover the Intel UHD Graphics 620.
 *
 * This stage only reads PCI configuration space.
 * No GPU registers are modified.
 *
 * Returns:
 *  0 on successful discovery.
 * -1 if discovery fails.
 */
static int pci_detect_intel_gpu(pci_device_t *gpu) {

    if (gpu == 0) {
        log_error("(PCI) invalid GPU descriptor");
        return -1;
    }

    static const char *bar_labels[PCI_BAR_COUNT] = {
        "(PCI) BAR0 base: ",
        "(PCI) BAR1 base: ",
        "(PCI) BAR2 base: ",
        "(PCI) BAR3 base: ",
        "(PCI) BAR4 base: ",
        "(PCI) BAR5 base: "
    };

    log_info("(PCI) hardware discovery started");

    if (pci_find_device(
            0x8086u,
            0x5917u,
            gpu
        ) != 0) {

        log_warning("(PCI) Intel UHD Graphics 620 not found");
        return -1;
    }

    log_info("(PCI) Intel GPU detected");

    log_hex32("(PCI) vendor ID: ", gpu->vendor_id);
    log_hex32("(PCI) device ID: ", gpu->device_id);

    log_u32("(PCI) bus: ", gpu->bus);
    log_u32("(PCI) device: ", gpu->device);
    log_u32("(PCI) function: ", gpu->function);

    log_hex32("(PCI) header type: ", gpu->header_type);

    /*
     * Read and decode the six standard BAR slots.
     */
    for (uint8_t i = 0; i < PCI_BAR_COUNT; i++) {

        pci_bar_t bar;

        if (pci_read_bar(gpu, i, &bar) != 0) {
            continue;
        }

        if (bar.base == 0) {
            continue;
        }

        log_hex64(bar_labels[i], bar.base);

        if (bar.is_io) {
            log_info("(PCI) BAR type: I/O space");
        } else if (bar.is_64bit) {
            log_info("(PCI) BAR type: 64-bit memory");
        } else {
            log_info("(PCI) BAR type: 32-bit memory");
        }

        if (bar.prefetchable) {
            log_info("(PCI) BAR is prefetchable");
        }

        /*
         * A 64-bit BAR occupies two consecutive slots.
         */
        if (bar.is_64bit) {
            i++;
        }
    }

    log_info("(PCI) Intel GPU discovery completed");

    return 0;
}

/*
* Continue booting after scheduler diagnostics finish.
*
* This function runs as a normal scheduled task,
* so it can safely wait while other tasks execute.
*/
static void boot_continuation_task(void)
{
    log_info("(BOOT) waiting for scheduler diagnostics");

    int diagnostic_status;

    do {
        diagnostic_status = diagnostics_scheduler_complete();

        if (diagnostic_status == 0) {
            scheduler_yield();
        }

    } while (diagnostic_status == 0);

    if (diagnostic_status > 0) {
        log_info("(BOOT) scheduler diagnostics passed");
    } else {
        log_error("(BOOT) scheduler diagnostics failed");
    }

    log_info("(BOOT) scheduler diagnostics completed");

    /* Report keyboard controller initialization. */
    if (keyboard_status == I8042_OK) {
        log_info("(DRIVERS) i8042 controller initialized");
    } else {
        log_error("(DRIVERS) i8042 controller initialization failed");
    }

    /* Start the existing system dashboard. */
    int dashboard_id = task_manager_start("dashboard");

    if (dashboard_id > 0) {
        log_info("(DASHBOARD) core dashboard started");
    } else {
        log_error("(DASHBOARD) core dashboard startup failed");
    }

    log_info("(BOOT) initialization sequence completed");

    /*
     * Transition from boot diagnostics
     * to the mission display.
     *
     * The existing header occupies the top 104 pixels.
     */
    framebuffer_fill_rect(
        0,
        104,
        framebuffer.width,
        framebuffer.height - 104u,
        0, 0, 0
    );

    /* Draw the two mission panels. */
    mission_display_init();
    mission_display_draw();

    /* Move the existing operator console below the panels. */
    console_set_region(32u, 416u);
    console_init();

    /* Start the existing terminal only after layout initialization. */
    int terminal_id = scheduler_add_task(terminal_task);

    if (terminal_id <= 0) {
        console_log("(BOOT) ERROR: terminal task registration failed");
    }
}

void kernel_main(uint32_t magic, uint32_t mbi_addr) {

    pci_device_t intel_gpu;
    int intel_gpu_status = -1;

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

	/* initializing the frame buffer (first initalization)*/
    if (framebuffer_init(mbi) != 0) {
        while (1)
            halt_cpu();
    }

    /* Clear framebuffer */
    framebuffer_fill_rect(0, 0, framebuffer.width, framebuffer.height, 0, 0, 0);

    /* Display boot logo */
    uint32_t logo_x = (framebuffer.width - MUTISO_LOGO_W) / 2;
    uint32_t logo_y = (framebuffer.height - MUTISO_LOGO_H_PX) / 2;
    framebuffer_draw_image(logo_x, logo_y, mutiso_logo, MUTISO_LOGO_W, MUTISO_LOGO_H_PX);

    /* initialize our global descriptor table (second initilization) */
    init_gdt();

    /* initialize our interrupt descriptor table (third initialization) */
    init_idt();

    /* initialize our programmable interrupt controller (fourth initialization) */
    pic_remap();

    /* Initialize physical memory management. (fifth initialization) */
    int pmm_status = pmm_init(mbi);

    /* Initialize and activate virtual memory paging. (sixth intialization) depends on successfull pmm initialization */
    if (pmm_status == 0) {

        if (paging_init() == 0) {
            paging_status = paging_enable();
        }
    }

	/* Kernel heap initialization (seventh initialization). */
	if (paging_status == 0) {
	    heap_status = heap_init();
	}
    
	/* scheduler initialization (eighth initialization) */
    scheduler_init();

    /* initialize programmable interval timer (nineth initialization) */
    init_pit();

    /* device drivers (disables or implementes touchpad and inbuild mouse clicks (mostly for laptops)) */
    /* Initialize the keyboard controller. (10th initialization) */
    keyboard_status = i8042_init();

    /* Transition to terminal */
    framebuffer_fill_rect(0, 0, framebuffer.width, framebuffer.height, 0, 0, 0);
    framebuffer_draw_image(32, 16, mutiso_logo_64, MUTISO_LOGO_64_W,MUTISO_LOGO_64_H_PX);

    /* Draw terminal header */
    draw_terminal_header();

    /* Initialize terminal below header (11th initialization) */
    console_init();

    /* Discover PCI hardware while interrupts remain disabled. */
    //pci_detect_intel_gpu();

    /* start our task manager in tasks directory */
    task_manager_init();
    
	/* Draw system dashboard after paging activation. */
	diagnostics_draw_dashboard(pmm_status);

    /*---------------------------------------------------------------------------LOG AREA-----------------------------------------------------------*/
	/* framebuffer logs */
	log_info("(FRAMEBUFFER) multiboot information captured and initialized famebuffer");
    log_hex32("(FRAMEBUFFER) address: ", (uint32_t)framebuffer.address);
    log_u32("(FRAMEBUFFER) height: ", framebuffer.height);
    log_u32("(FRAMEBUFFER) pitch: ", framebuffer.pitch);
    log_u64("(FRAMEBUFFER) size bytes: ", (uint64_t)framebuffer.pitch * framebuffer.height);

    /* GDT, IDT, PIC LOGS */
    log_info("(GDT) initialized");
    log_info("(IDT) initialized");
    log_info("(PIC) initialized");

	/* physcial memory managmenet logs */
    diagnostics_pmm(pmm_status);

    /* Inspect CPU memory-type configuration. */
    //diagnostics_cpu_memory_types();
    
    /* paging and virtual memory logs */
    if (paging_status == 0) {
        log_info("(PAGING) enabled");
        diagnostics_paging();
        diagnostics_write_protection();
    }

    /* Kernel heap diagnostics. */
    if (heap_status == 0) {
        log_info("(HEAP) initialized");
        log_hex32("(HEAP) virtual start: ", 0xD0000000u);
        log_u32("(HEAP) initial capacity: ", 4096u);
        log_u32("(HEAP) maximum capacity: ", 16u * 1024u * 1024u);
        if(paging_status == 0){
        	diagnostics_heap();
        }
    } else if (paging_status != 0) {
        log_warning("(HEAP) skipped: paging unavailable");
    } else {
        log_error("(HEAP) initialization failed");
    }

    /* SCHEDULER, PIT LOGS */
    log_info("(SCHEDULER) initialized");
    log_info("(PIT) initialized");
    
    /* Register the dynamic scheduler lifecycle tests. */
    diagnostics_scheduler();
    
    /* Register the task that continues boot after diagnostics. */
    int boot_task_id = scheduler_add_task(
        boot_continuation_task
    );
    
    if (boot_task_id > 0) {
        log_info("(BOOT) continuation task registered");
    } else {
        log_error("(BOOT) continuation task registration failed");
    }

    if (tasks_register_builtins() == 0) {
        log_info("(TASK MANAGER) built-in tasks registered");
    } else {
        log_error("(TASK MANAGER) built-in task registration failed");
    }

    /* Discover PCI hardware while interrupts remain disabled. */
    intel_gpu_status = pci_detect_intel_gpu(&intel_gpu);

    /* Inspect CPU memory-type configuration. */
    diagnostics_cpu_memory_types();

    /* Test Intel GPU MMIO mapping and unmapping. */
    diagnostics_mmio();

    /*
     * Initialize the Intel backlight driver.
     * This initial stage only reads GPU registers.
    */
    if (intel_gpu_status == 0) {

        if (intel_backlight_init(&intel_gpu) == 0) {
            log_info("(BOOT) Intel backlight driver initialized");
        } else {
            log_warning("(BOOT) Intel backlight driver initialization failed");
        }

    } else {
        log_warning("(BOOT) Intel backlight driver skipped: GPU unavailable");
    }

	/* enable interrupts */
	log_info("(INTERRUPTS) enabling kernel interrupts .....");
	enable_interrupts();

    while (1) {
        halt_cpu();
    }
}
