#ifndef MULTIBOOT_H
#define MULTIBOOT_H

#include <stdint.h>
#include <stddef.h>

#define MULTIBOOT_BOOTLOADER_MAGIC 0x2BADB002
#define MULTIBOOT_INFO_FRAMEBUFFER (1u << 12) /* this represents this 00000000 00000000 00010000 00000000 the 1 bit should be there to signify that the frambuffer information was returned */ 
#define MULTIBOOT_INFO_MEMORY_MAP (1u << 6) /* this represents this 00000000 00000000 00000000 00100000 the 1 bit should be there to signify that the memory information was returned */

typedef struct __attribute__((packed)) {

    // General information
    uint32_t flags;                 // Offset 0
    uint32_t mem_lower;             // Offset 4
    uint32_t mem_upper;             // Offset 8
    uint32_t boot_device;           // Offset 12
    uint32_t cmdline;               // Offset 16
    uint32_t mods_count;            // Offset 20
    uint32_t mods_addr;             // Offset 24

    // Symbol table information
    uint32_t syms[4];               // Offset 28

    // Memory map and other information
    uint32_t mmap_length;           // Offset 44
    uint32_t mmap_addr;             // Offset 48
    uint32_t drives_length;         // Offset 52
    uint32_t drives_addr;           // Offset 56
    uint32_t config_table;          // Offset 60
    uint32_t boot_loader_name;      // Offset 64
    uint32_t apm_table;             // Offset 68
    uint32_t vbe_control_info;      // Offset 72
    uint32_t vbe_mode_info;         // Offset 76

    // VBE information
    uint16_t vbe_mode;              // Offset 80
    uint16_t vbe_interface_seg;     // Offset 82
    uint16_t vbe_interface_off;     // Offset 84
    uint16_t vbe_interface_len;     // Offset 86

    // Framebuffer information
    uint64_t framebuffer_addr;      // Offset 88
    uint32_t framebuffer_pitch;     // Offset 96
    uint32_t framebuffer_width;    // Offset 100
    uint32_t framebuffer_height;   // Offset 104
    uint8_t framebuffer_bpp;       // Offset 108
    uint8_t framebuffer_type;      // Offset 109

    // Framebuffer colour information
    union {
        struct __attribute__((packed)) {
            uint32_t palette_addr;
            uint16_t num_colors;
        } indexed;

        struct {
            uint8_t red_field_position;
            uint8_t red_mask_size;
            uint8_t green_field_position;
            uint8_t green_mask_size;
            uint8_t blue_field_position;
            uint8_t blue_mask_size;
        } rgb;
    } color_info;

} multiboot_info_t;

_Static_assert(offsetof(multiboot_info_t, flags) == 0,"Invalid flags offset");
_Static_assert(offsetof(multiboot_info_t, mmap_length) == 44,"Invalid memory map offset");
_Static_assert(offsetof(multiboot_info_t, framebuffer_addr) == 88, "Invalid framebuffer address offset");
_Static_assert(offsetof(multiboot_info_t, framebuffer_pitch) == 96, "Invalid framebuffer pitch offset");
_Static_assert(offsetof(multiboot_info_t, framebuffer_width) == 100, "Invalid framebuffer width offset");
_Static_assert(offsetof(multiboot_info_t, framebuffer_height) == 104, "Invalid framebuffer height offset");
_Static_assert(offsetof(multiboot_info_t, framebuffer_bpp) == 108, "Invalid framebuffer bpp offset");
_Static_assert(offsetof(multiboot_info_t, framebuffer_type) == 109, "Invalid framebuffer type offset");
_Static_assert(sizeof(multiboot_info_t) == 116, "Invalid Multiboot structure size");


typedef struct __attribute__((packed)){
	uint32_t size;
	uint64_t addr;
	uint64_t len;
	uint32_t type;
}multiboot_mmap_entry_t;

_Static_assert(sizeof(multiboot_mmap_entry_t) == 24, "Invalid Multiboot memory map entry size");
_Static_assert(offsetof(multiboot_mmap_entry_t, addr) == 4, "Invalid memory map address offset");
_Static_assert(offsetof(multiboot_mmap_entry_t, len) == 12, "Invalid memory map length offset");
_Static_assert(offsetof(multiboot_mmap_entry_t, type) == 20, "Invalid memory map type offset");

#endif
