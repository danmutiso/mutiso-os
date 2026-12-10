#ifndef FRAMEBUFFER_H
#define FRAMEBUFFER_H

#include <stdint.h>
#include "../boot/multiboot.h"

typedef struct {
    volatile uint8_t *address;

    uint32_t width;
    uint32_t height;
    uint32_t pitch;

    uint8_t bpp;
    uint8_t bytes_per_pixel;

    uint8_t red_position;
    uint8_t red_mask_size;

    uint8_t green_position;
    uint8_t green_mask_size;

    uint8_t blue_position;
    uint8_t blue_mask_size;

} framebuffer_t;

extern framebuffer_t framebuffer;

int framebuffer_init(const multiboot_info_t *mbi);
void framebuffer_put_pixel(uint32_t x, uint32_t y, uint8_t r, uint8_t g, uint8_t b);
void framebuffer_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint8_t r, uint8_t g, uint8_t b);
void framebuffer_draw_char(uint32_t x, uint32_t y, char c, uint8_t r, uint8_t g, uint8_t b);
void framebuffer_draw_string(uint32_t x, uint32_t y, const char *text, uint8_t r, uint8_t g, uint8_t b);
void framebuffer_draw_image(uint32_t x, uint32_t y,
                            const uint32_t *pixels,
                            uint32_t image_width,
                            uint32_t image_height);
  
void framebuffer_scroll_up(uint32_t x, uint32_t y,
                           uint32_t width, uint32_t height,
                           uint32_t pixels);

#endif
