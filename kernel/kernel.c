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

static void draw_terminal_header(void) {

    /* Operating system identity */
    framebuffer_draw_string(
        120, 24,
        "MUTISO OS",
        220, 220, 220
    );

    /* Version and architecture */
    framebuffer_draw_string(
        120, 48,
        "Version 0.1 | i686 | 32-bit",
        170, 170, 170
    );

    /* Kernel status */
    framebuffer_draw_string(
        120, 72,
        "KERNEL READY",
        120, 190, 130
    );

    /* Right-side system information */
    framebuffer_draw_string(
        864, 32,
        "UPTIME  --:--:--",
        190, 190, 190
    );

    framebuffer_draw_string(
        920, 56,
        "CONSOLE 0",
        190, 190, 190
    );

    /* Horizontal separator */
    framebuffer_fill_rect(
        32, 100,
        framebuffer.width - 64,
        1,
        90, 90, 90
    );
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
    console_log("GDT initialized");
    console_log("PIC initialized");
    console_log("IDT initialized");
    console_log("Scheduler initialized");
    console_log("PIT initialized");
    if (keyboard_status == I8042_OK) {
        console_log("i8042 controller initialized");
    } else {
        console_log("i8042 controller initialization failed");
    }
	console_log("Enabling interrupts");

    enable_interrupts();

    while (1) {
        halt_cpu();
    }
}
