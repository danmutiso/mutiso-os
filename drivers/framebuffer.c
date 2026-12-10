#include "framebuffer.h"
#include "font.h"

framebuffer_t framebuffer;

static int valid_channel(uint8_t position,
                         uint8_t mask_size,
                         uint8_t bpp) {

    if (mask_size == 0 || mask_size > 8)
        return 0;

    if (position >= bpp)
        return 0;

    if ((uint16_t)position + mask_size > bpp)
        return 0;

    return 1;
}

static uint64_t channel_mask(uint8_t position, uint8_t mask_size) {
    return ((1ULL << mask_size) - 1) << position;
}

int framebuffer_init(const multiboot_info_t *mbi) {

	framebuffer.address = 0;
	
    if (mbi == 0)
        return -1;

    if (!(mbi->flags & MULTIBOOT_INFO_FRAMEBUFFER))
        return -1;

    if (mbi->framebuffer_type != 1)
        return -1;

    if (mbi->framebuffer_bpp != 24 &&
        mbi->framebuffer_bpp != 32)
        return -1;

    uint32_t bytes_per_pixel = mbi->framebuffer_bpp / 8;

    uint64_t row_bytes =
        (uint64_t)mbi->framebuffer_width * bytes_per_pixel;

    uint64_t fb_size =
        (uint64_t)mbi->framebuffer_pitch * mbi->framebuffer_height;

    uint64_t fb_addr = mbi->framebuffer_addr;

    if (mbi->framebuffer_width == 0 ||
        mbi->framebuffer_height == 0 ||
        mbi->framebuffer_pitch < row_bytes)
        return -1;

    if (fb_addr > UINT32_MAX ||
        fb_size == 0 ||
        fb_size - 1 > UINT32_MAX - fb_addr)
        return -1;

    uint8_t r_pos  = mbi->color_info.rgb.red_field_position;
    uint8_t r_mask = mbi->color_info.rgb.red_mask_size;
    
    uint8_t g_pos  = mbi->color_info.rgb.green_field_position;
    uint8_t g_mask = mbi->color_info.rgb.green_mask_size;
    
    uint8_t b_pos  = mbi->color_info.rgb.blue_field_position;
    uint8_t b_mask = mbi->color_info.rgb.blue_mask_size;

    // Temporary Multiboot 1 RGB compatibility fallback
    if (r_mask == 0 &&
        g_pos == 16 && g_mask == 8 &&
        b_pos == 8 && b_mask == 8) {
    
        r_pos = 16;
        r_mask = 8;
    
        g_pos = 8;
        g_mask = 8;
    
        b_pos = 0;
        b_mask = 8;
    }

    if (!valid_channel(r_pos, r_mask, mbi->framebuffer_bpp))
        return -1;
    
    if (!valid_channel(g_pos, g_mask, mbi->framebuffer_bpp))
        return -1;
    
    if (!valid_channel(b_pos, b_mask, mbi->framebuffer_bpp))
        return -1;

    uint64_t red_mask = channel_mask(r_pos, r_mask);
    
    uint64_t green_mask = channel_mask(g_pos, g_mask);
    
    uint64_t blue_mask = channel_mask(b_pos, b_mask);
    
    if ((red_mask & green_mask) ||
        (red_mask & blue_mask) ||
        (green_mask & blue_mask))
        return -1;
        
    framebuffer.address = (volatile uint8_t *)(uint32_t)fb_addr;

    framebuffer.width = mbi->framebuffer_width;
    framebuffer.height = mbi->framebuffer_height;
    framebuffer.pitch = mbi->framebuffer_pitch;

    framebuffer.bpp = mbi->framebuffer_bpp;
    framebuffer.bytes_per_pixel = bytes_per_pixel;

    framebuffer.red_position = r_pos;
    framebuffer.red_mask_size = r_mask;
    
    framebuffer.green_position = g_pos;
    framebuffer.green_mask_size = g_mask;
    
    framebuffer.blue_position = b_pos;
    framebuffer.blue_mask_size = b_mask;

    return 0;
}

static uint32_t pack_channel(uint8_t value,
                             uint8_t position,
                             uint8_t mask_size) {

    uint32_t maximum = (1u << mask_size) - 1;

    uint32_t scaled =
        ((uint32_t)value * maximum + 127) / 255;

    return scaled << position;
}

void framebuffer_put_pixel(uint32_t x, uint32_t y,
                           uint8_t r, uint8_t g, uint8_t b) {

    if (framebuffer.address == 0)
        return;

    if (x >= framebuffer.width || y >= framebuffer.height)
        return;

    uint64_t offset =
        (uint64_t)y * framebuffer.pitch +
        (uint64_t)x * framebuffer.bytes_per_pixel;

    volatile uint8_t *pixel = framebuffer.address + offset;

    uint32_t color =
        pack_channel(r, framebuffer.red_position,
                     framebuffer.red_mask_size) |
        pack_channel(g, framebuffer.green_position,
                     framebuffer.green_mask_size) |
        pack_channel(b, framebuffer.blue_position,
                     framebuffer.blue_mask_size);

    for (uint32_t i = 0; i < framebuffer.bytes_per_pixel; i++) {
        pixel[i] = (color >> (i * 8)) & 0xFF;
    }
}

void framebuffer_draw_image(uint32_t x, uint32_t y,
                            const uint32_t *pixels,
                            uint32_t image_width,
                            uint32_t image_height) {

    if (framebuffer.address == 0 || pixels == 0)
        return;

    if (x >= framebuffer.width || y >= framebuffer.height)
        return;

    for (uint32_t row = 0;
         row < image_height && row < framebuffer.height - y;
         row++) {

        for (uint32_t col = 0;
             col < image_width && col < framebuffer.width - x;
             col++) {

            uint32_t pixel = pixels[row * image_width + col];

            uint32_t alpha = (pixel >> 24) & 0xFF;

            if (alpha == 0)
                continue;

            uint32_t red   = (pixel >> 16) & 0xFF;
            uint32_t green = (pixel >> 8)  & 0xFF;
            uint32_t blue  = pixel & 0xFF;

            /* Blend against our black boot background. */
            red   = (red   * alpha) / 255;
            green = (green * alpha) / 255;
            blue  = (blue  * alpha) / 255;

            framebuffer_put_pixel(x + col, y + row,
                                   red, green, blue);
        }
    }
}

void framebuffer_fill_rect(uint32_t x, uint32_t y,
                            uint32_t width, uint32_t height,
                            uint8_t r, uint8_t g, uint8_t b) {
	if (framebuffer.address == 0)
	    return;
	
	if (x >= framebuffer.width || y >= framebuffer.height)
	    return;
	
	if (width > framebuffer.width - x ||
	    height > framebuffer.height - y)
	    return;

    for (uint32_t row = 0; row < height; row++) {

        for (uint32_t col = 0; col < width; col++) {

            framebuffer_put_pixel(x + col, y + row, r, g, b);

        }
    }
}

void framebuffer_draw_string(uint32_t x, uint32_t y,
                             const char *text,
                             uint8_t r, uint8_t g, uint8_t b) {

    if (text == 0)
        return;

    while (*text) {

        framebuffer_draw_char(
            x, y, *text,
            r, g, b
        );

        x += FONT_WIDTH;

        text++;
    }
}


void framebuffer_scroll_up(uint32_t x, uint32_t y,
                           uint32_t width, uint32_t height,
                           uint32_t pixels)
{
    if (framebuffer.address == 0)
        return;

    if (x >= framebuffer.width || y >= framebuffer.height)
        return;

    if (width > framebuffer.width - x ||
        height > framebuffer.height - y)
        return;

    if (pixels == 0 || pixels >= height)
        return;

    uint32_t bytes_per_pixel = framebuffer.bytes_per_pixel;

    volatile uint8_t *base =
        framebuffer.address +
        (uint64_t)y * framebuffer.pitch +
        (uint64_t)x * bytes_per_pixel;

    /*
     * Fast path for aligned 32-bit framebuffers.
     */
    if (framebuffer.bpp == 32 &&
        ((uintptr_t)base % 4) == 0 &&
        (framebuffer.pitch % 4) == 0)
    {
        uint32_t row_pixels = width;

        volatile uint32_t *pixel_base =
            (volatile uint32_t *)base;

        uint32_t pitch_pixels = framebuffer.pitch / 4;

        /* Move rows upward. */
        for (uint32_t row = 0; row < height - pixels; row++) {

            volatile uint32_t *destination =
                pixel_base + (uint64_t)row * pitch_pixels;

            volatile uint32_t *source =
                pixel_base + (uint64_t)(row + pixels) * pitch_pixels;

            for (uint32_t column = 0; column < row_pixels; column++)
                destination[column] = source[column];
        }

        /* Clear the newly exposed bottom rows. */
        volatile uint32_t *bottom =
            pixel_base + (uint64_t)(height - pixels) * pitch_pixels;

        for (uint32_t row = 0; row < pixels; row++) {

            volatile uint32_t *destination =
                bottom + (uint64_t)row * pitch_pixels;

            for (uint32_t column = 0; column < row_pixels; column++)
                destination[column] = 0;
        }

        return;
    }

    /*
     * Generic fallback for other framebuffer formats.
     */
    uint64_t row_bytes = (uint64_t)width * bytes_per_pixel;

    for (uint32_t row = 0; row < height - pixels; row++) {

        volatile uint8_t *destination =
            base + (uint64_t)row * framebuffer.pitch;

        volatile uint8_t *source =
            base + (uint64_t)(row + pixels) * framebuffer.pitch;

        for (uint64_t byte = 0; byte < row_bytes; byte++)
            destination[byte] = source[byte];
    }

    framebuffer_fill_rect(
        x,
        y + height - pixels,
        width,
        pixels,
        0, 0, 0
    );
}

