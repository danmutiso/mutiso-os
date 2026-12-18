#include "framebuffer.h"
#include "font.h"

framebuffer_t framebuffer;

/* verify that the RGB postions and mask sizes (start of color postions and bits occupied by the colors) are correct and safe to use. if not abort */
static int valid_channel(uint8_t position, uint8_t mask_size, uint8_t bpp) {

    if (mask_size == 0 || mask_size > 8)
        return 0;

    if (position >= bpp)
        return 0;

    if ((uint16_t)position + mask_size > bpp)
        return 0;

    return 1;
}

/* this uses shifting and bit subtraction to shift the the bits for the different RGB colors . the outcome is as below */
/*
    Red:   00000000 11111111 00000000 00000000
    Green: 00000000 00000000 11111111 00000000
    Blue:  00000000 00000000 00000000 11111111
*/
static uint64_t channel_mask(uint8_t position, uint8_t mask_size) {
    return ((1ULL << mask_size) - 1) << position;
}

/* initializing the framebuffer by setting up the frame buffer address, the RGB positions and masks, the pitch, bpp and so on. */
int framebuffer_init(const multiboot_info_t *mbi) {

	framebuffer.address = 0;
	
    /* check whether the passed mbi or multboot information is null or is populated. if null return false. (-1)*/
    if (mbi == 0){
        return -1;
    }

    /* check whether the framebuffer information bit is on which means that well the information has been returned or is there . if not so we halt */
    if (!(mbi->flags & MULTIBOOT_INFO_FRAMEBUFFER)){
        return -1;
    }

    /* frambuffer_type has 3 types 0 to signify indexed colour (colour pallete) 1 to signify direct RGB color what we want. 2 to signify tex mode framebuffer*/
    if (mbi->framebuffer_type != 1){
        return -1;
    }
     
    /* framebuffer_bpp means bits per pixcel which tells us how many memory bits do we use to represent the color of one pixel. so here we only accept two formats 24 bits and 32 bits. if neither we return -1 with an error */
    if (mbi->framebuffer_bpp != 24 && mbi->framebuffer_bpp != 32){
        return -1;
    }

    /* bytes per pixel we get this by dividing the bits by 8 as one bytes is equal to 8 bits hence we divide the bits we get using 8 */
    uint32_t bytes_per_pixel = mbi->framebuffer_bpp / 8;

    /* get the number of bytes that go into one row hence we get the width of our framebuffer and multiply it with number of bytes needed to represent on colored pixel */
    /* we do not take this as our pitch as we might have some reserved bytes at the end of the calcualted row_bytes hence not good to use as pitch */
    uint64_t row_bytes = (uint64_t)mbi->framebuffer_width * bytes_per_pixel;

    /* we get the framebuffer size or in lame terms , the size of the screen . the pitch is the number of bytes of one row and number of bytes we need to write in one row before we got the next row in lame terms. */
    /* hence taking one row and multiplying it by the height we get the framebuffer size. all this are passed in the structur we have in multiboot.h */
    uint64_t fb_size = (uint64_t)mbi->framebuffer_pitch * mbi->framebuffer_height;

    /* the address of our framebuffer. we get this from our structure in framebuffer.h header file*/
    uint64_t fb_addr = mbi->framebuffer_addr;

    /* check that the width , height and pitch of our frame buffer has been populated if not then the information is either corrupt or wrong */
    if (mbi->framebuffer_width == 0 || mbi->framebuffer_height == 0 || mbi->framebuffer_pitch < row_bytes){
        return -1;
    }

    /* check if the frambuffer add is greater than 32 bit address as it should not be given this is a 32 bit os , check if the size is populated from our calcualations above */
    if (fb_addr > UINT32_MAX || fb_size == 0 || fb_size - 1 > UINT32_MAX - fb_addr){
        return -1;
    }

    /* starting bit position of red */
    uint8_t r_pos  = mbi->color_info.rgb.red_field_position;
    /* number of bits occupied by red*/
    uint8_t r_mask = mbi->color_info.rgb.red_mask_size;
    
    /* starting bit position of green */
    uint8_t g_pos  = mbi->color_info.rgb.green_field_position;
    /* number of bits occupied by green */
    uint8_t g_mask = mbi->color_info.rgb.green_mask_size;
    
    /* starting bit position of blue */
    uint8_t b_pos  = mbi->color_info.rgb.blue_field_position;
    /* number of bits occupied by blue */
    uint8_t b_mask = mbi->color_info.rgb.blue_mask_size;

    /* Temporary Multiboot 1 RGB compatibility fallback. if the information we get above is not what we expect, we use the the one given below. */
    if (r_mask == 0 && g_pos == 16 && g_mask == 8 && b_pos == 8 && b_mask == 8) {
        
        r_pos = 16;
        r_mask = 8;
    
        g_pos = 8;
        g_mask = 8;
    
        b_pos = 0;
        b_mask = 8;
    }

    /* second check though kinda of repetition but valie to check that the postions and masks are correct and are what we expect */
    if (!valid_channel(r_pos, r_mask, mbi->framebuffer_bpp)){
        return -1;
    }
    
    if (!valid_channel(g_pos, g_mask, mbi->framebuffer_bpp)){
        return -1;
    }
    
    if (!valid_channel(b_pos, b_mask, mbi->framebuffer_bpp)){
        return -1;
    }
    
    /* shifts the bit. explain above in the function implemetation at start of the file */
    uint64_t red_mask = channel_mask(r_pos, r_mask);
    uint64_t green_mask = channel_mask(g_pos, g_mask);
    uint64_t blue_mask = channel_mask(b_pos, b_mask);
    
    /* bitwise operations for checking if any of them are equal to each other if yes then abort or return fail because that means there is an overlap with the RGB */
    if ((red_mask & green_mask) || (red_mask & blue_mask) || (green_mask & blue_mask)){
        return -1;
    }
        
    /* this seems like greek but then its simple. below is how we break it down */
    /*
        (uint32_t)fb_addr converts fb_addr into a 32 bit unsigned integer
        (volatile uint8_t *) converts that integer into a pointer to an 8 bit unsigned integer (uint8_t)
        volatile means do not optimize memory or cache for this as compilers do so sometimes during compilation time.
    */
    framebuffer.address = (volatile uint8_t *)(uint32_t)fb_addr;

    /* the rest from here are just simple assignments with variables or data from our structure */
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

static uint32_t pack_channel(uint8_t value, uint8_t position, uint8_t mask_size) {
    uint32_t maximum = (1u << mask_size) - 1;
    uint32_t scaled = ((uint32_t)value * maximum + 127) / 255;
    return scaled << position;
}

void framebuffer_put_pixel(uint32_t x, uint32_t y, uint8_t r, uint8_t g, uint8_t b) {
    if (framebuffer.address == 0){
        return;
    }
    
    if (x >= framebuffer.width || y >= framebuffer.height){
        return;
    }

    uint64_t offset = (uint64_t)y * framebuffer.pitch + (uint64_t)x * framebuffer.bytes_per_pixel;
    volatile uint8_t *pixel = framebuffer.address + offset;
    uint32_t color = pack_channel(r, framebuffer.red_position,framebuffer.red_mask_size) | pack_channel(g, framebuffer.green_position, framebuffer.green_mask_size) | pack_channel(b, framebuffer.blue_position, framebuffer.blue_mask_size);

    for (uint32_t i = 0; i < framebuffer.bytes_per_pixel; i++) {
        pixel[i] = (color >> (i * 8)) & 0xFF;    
    }
}

void framebuffer_draw_image(uint32_t x, uint32_t y, const uint32_t *pixels, uint32_t image_width, uint32_t image_height) {
    if (framebuffer.address == 0 || pixels == 0){
        return;
    }

    if (x >= framebuffer.width || y >= framebuffer.height){
        return;
    }

    for (uint32_t row = 0; row < image_height && row < framebuffer.height - y; row++) {
        for (uint32_t col = 0; col < image_width && col < framebuffer.width - x; col++) {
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

            framebuffer_put_pixel(x + col, y + row, red, green, blue);
        }
    }
}

void framebuffer_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint8_t r, uint8_t g, uint8_t b) {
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

void framebuffer_draw_string(uint32_t x, uint32_t y, const char *text, uint8_t r, uint8_t g, uint8_t b) {
    if (text == 0)
        return;

    while (*text) {
        framebuffer_draw_char(x, y, *text,r, g, b);
        x += FONT_WIDTH;
        text++;
    }
}


void framebuffer_scroll_up(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t pixels){
    if (framebuffer.address == 0){
        return;
    }

    if (x >= framebuffer.width || y >= framebuffer.height){
        return;
    }

    if (width > framebuffer.width - x || height > framebuffer.height - y){
        return;
    }

    if (pixels == 0 || pixels >= height){
        return;
    }

    uint32_t bytes_per_pixel = framebuffer.bytes_per_pixel;

    volatile uint8_t *base = framebuffer.address + (uint64_t)y * framebuffer.pitch + (uint64_t)x * bytes_per_pixel;

    /*
     * Fast path for aligned 32-bit framebuffers.
     */
    if (framebuffer.bpp == 32 && ((uintptr_t)base % 4) == 0 && (framebuffer.pitch % 4) == 0){
        uint32_t row_pixels = width;
        volatile uint32_t *pixel_base =(volatile uint32_t *)base;
        uint32_t pitch_pixels = framebuffer.pitch / 4;

        /* Move rows upward. */
        for (uint32_t row = 0; row < height - pixels; row++) {
            volatile uint32_t *destination = pixel_base + (uint64_t)row * pitch_pixels;
            volatile uint32_t *source = pixel_base + (uint64_t)(row + pixels) * pitch_pixels;

            for (uint32_t column = 0; column < row_pixels; column++){
                destination[column] = source[column];
            }
        }

        /* Clear the newly exposed bottom rows. */
        volatile uint32_t *bottom = pixel_base + (uint64_t)(height - pixels) * pitch_pixels;
        for (uint32_t row = 0; row < pixels; row++) {
            volatile uint32_t *destination = bottom + (uint64_t)row * pitch_pixels;

            for (uint32_t column = 0; column < row_pixels; column++){
                destination[column] = 0;
            }
        }
        return;
    }

    /*
     * Generic fallback for other framebuffer formats.
     */
    uint64_t row_bytes = (uint64_t)width * bytes_per_pixel;

    for (uint32_t row = 0; row < height - pixels; row++) {
        volatile uint8_t *destination = base + (uint64_t)row * framebuffer.pitch;
        volatile uint8_t *source = base + (uint64_t)(row + pixels) * framebuffer.pitch;

        for (uint64_t byte = 0; byte < row_bytes; byte++){
            destination[byte] = source[byte];
        }
    }

    framebuffer_fill_rect(x, y + height - pixels, width, pixels, 0, 0, 0);
}

