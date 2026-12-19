#include "pmm.h"
#include <stdint.h>
#include <stddef.h>

extern uint8_t kernel_start;
extern uint8_t kernel_end;

#define FRAME_SIZE 4096u //each physical frame is 4096 bytes
#define FRAME_SHIFT 12u //shifting a frame number left by 12 converts it to its physical address

#define MAX_PHYSICAL_FRAMES 1048576u //number of 4kb frames in our 4GB addressable physical range.
#define BITMAP_WORDS (MAX_PHYSICAL_FRAMES / 32u) //each uint32_t stores 32 frame states.
#define MAX_PHYSICAL_MEMORY 0x100000000ULL

static uint32_t frame_bitmap[BITMAP_WORDS]; //the actual array storing those states
static uint32_t allocation_bitmap[BITMAP_WORDS]; // keep track of the researved frames and allocated frames.
static uint32_t total_frames; //how many frames our manager tracks
static uint32_t available_frames;
static uint32_t used_frames; //how many frames are currently marked occupied

static void pmm_bitmap_init(void) {
    for(uint32_t i = 0; i < BITMAP_WORDS; i++){
        frame_bitmap[i] = 0xFFFFFFFF;
        allocation_bitmap[i] = 0x00000000;
    }

    total_frames = MAX_PHYSICAL_FRAMES;
    available_frames = 0;
    used_frames = total_frames;
}

static void frame_mark_free(uint32_t frame){

    if(frame >= MAX_PHYSICAL_FRAMES){
        return;
    }

    uint32_t word_index = frame / 32;
    uint32_t bit_position = frame % 32;

    uint32_t mask = 1u << bit_position;

    if(frame_bitmap[word_index] & mask){
        frame_bitmap[word_index] &= ~mask;
        used_frames--;
    }
}

static void pmm_mark_region_free(uint64_t region_start, uint64_t region_end) {

    if(region_start >= region_end){
        return;
    }

    if(region_start >= MAX_PHYSICAL_MEMORY){
        return;
    }

    if(region_end > MAX_PHYSICAL_MEMORY){
        region_end = MAX_PHYSICAL_MEMORY;
    }

    uint64_t first_frame = (region_start + FRAME_SIZE - 1) / FRAME_SIZE;
    uint64_t end_frame = region_end / FRAME_SIZE;

    for(uint64_t frame = first_frame; frame < end_frame; frame++){
        frame_mark_free((uint32_t)frame);
    }
}

static void frame_mark_used(uint32_t frame){

    if(frame >= MAX_PHYSICAL_FRAMES){
        return;
    }

    uint32_t word_index = frame / 32;
    uint32_t bit_position = frame % 32;

    uint32_t mask = 1u << bit_position;

    if(!(frame_bitmap[word_index] & mask)){
        frame_bitmap[word_index] |= mask;
        used_frames++;
    }
}

static void pmm_mark_region_used(uint64_t region_start, uint64_t region_end) {

    if(region_start >= region_end){
        return;
    }

    if(region_start >= MAX_PHYSICAL_MEMORY){
        return;
    }

    if(region_end > MAX_PHYSICAL_MEMORY){
        region_end = MAX_PHYSICAL_MEMORY;
    }

    uint64_t first_frame = region_start / FRAME_SIZE;
    uint64_t end_frame = (region_end + FRAME_SIZE - 1) / FRAME_SIZE;

    for(uint64_t frame = first_frame; frame < end_frame; frame++){
        frame_mark_used((uint32_t)frame);
    }
}

static void pmm_reserve_kernel(void){

    uint64_t kernel_start_addr = (uint64_t)(uintptr_t)&kernel_start;
    uint64_t kernel_end_addr = (uint64_t)(uintptr_t)&kernel_end;

    pmm_mark_region_used(kernel_start_addr,kernel_end_addr);
}

static void pmm_reserve_multiboot_info(multiboot_info_t *mbi){

    uint64_t mbi_start = (uint64_t)(uintptr_t)mbi;
    uint64_t mbi_end = mbi_start + sizeof(multiboot_info_t);
    pmm_mark_region_used(mbi_start, mbi_end);
}

static void pmm_reserve_memory_map(multiboot_info_t *mbi){

    uint64_t mmap_start = mbi->mmap_addr;
    uint64_t mmap_end = mmap_start + mbi->mmap_length;
    pmm_mark_region_used(mmap_start, mmap_end);
}

static int pmm_reserve_framebuffer(multiboot_info_t *mbi){

    if(!(mbi->flags & MULTIBOOT_INFO_FRAMEBUFFER)){
        return 0;
    }

    if(mbi->framebuffer_pitch == 0 || mbi->framebuffer_height == 0){
        return -1;
    }

    uint64_t framebuffer_start = mbi->framebuffer_addr;
    uint64_t framebuffer_size = (uint64_t)mbi->framebuffer_pitch * mbi->framebuffer_height;

    if(framebuffer_start > UINT64_MAX - framebuffer_size){
        return -1;
    }

    uint64_t framebuffer_end = framebuffer_start + framebuffer_size;
    pmm_mark_region_used(framebuffer_start, framebuffer_end);

    return 0;
}

static int frame_is_used(uint32_t frame) {

    if(frame >= MAX_PHYSICAL_FRAMES){
        return 1;
    }

    uint32_t word_index = frame / 32;
    uint32_t bit_position = frame % 32;

    uint32_t mask = 1u << bit_position;
    return (frame_bitmap[word_index] & mask) != 0;
}

static int pmm_process_memory_map(uintptr_t map_start, uintptr_t map_end, int available){

    uint8_t *current = (uint8_t*)map_start;

    while((uintptr_t)current < map_end){

        uintptr_t remaining =
            map_end - (uintptr_t)current;

        if(remaining < sizeof(uint32_t)){
            return -1;
        }

        multiboot_mmap_entry_t *entry = (multiboot_mmap_entry_t*)current;

        if(entry->size < 20){
            return -1;
        }

        uint64_t record_size = (uint64_t)entry->size + sizeof(entry->size);

        if(record_size > remaining){
            return -1;
        }

        if(entry->addr > UINT64_MAX - entry->len){
            return -1;
        }

        if(entry->len > 0){

            uint64_t region_start = entry->addr;
            uint64_t region_end = entry->addr + entry->len;

            if(available && entry->type == 1){
                pmm_mark_region_free(region_start, region_end);
            }

            if(!available && entry->type != 1){
                pmm_mark_region_used(region_start, region_end);
            }
        }

        current += (uintptr_t)record_size;
    }

    return 0;
}

int pmm_init(multiboot_info_t *mbi){
	/* check whether the multiboot information is null or has values populated in it. if null we return with error */
	if(mbi == NULL){
		return -1;
	}

	/* check whether the returned multiboot information has memory flag set or populated which means that indeed we get memory information inside our mbi */
	if(!(mbi->flags & MULTIBOOT_INFO_MEMORY_MAP)){
		return -1;
	}

	/* check whether the memory address field, and the length of our memory from the returned multiboot information (memory information) is populated */
	if(mbi->mmap_length == 0 || mbi->mmap_addr == 0){
		return -1;
	}

	/* validation of the values we have gotten before we continue. we cannot just use them because the first ones are correct. we must validate */
	uintptr_t map_start = (uintptr_t)mbi->mmap_addr;
	if(mbi->mmap_length > UINTPTR_MAX - map_start){
		return -1;
	}

	/* get the end of our memory map. we get this by adding the start point of our memory map to the lenght of the memory map */
	uintptr_t map_end = map_start + mbi->mmap_length;

	/* initiate the bimap */
	pmm_bitmap_init();

	/* First pass: mark available memory as free. */
	if(pmm_process_memory_map(map_start, map_end, 1) != 0){
	    return -1;
	}

	/* Reserve the first 1 MiB of physical memory. */
	pmm_mark_region_used(0, 0x100000);

	/* Second pass: ensure reserved regions remain occupied. */
	if(pmm_process_memory_map(map_start, map_end, 0) != 0){
	    return -1;
	}

	pmm_reserve_kernel();
	pmm_reserve_multiboot_info(mbi);
	pmm_reserve_memory_map(mbi);
	if(pmm_reserve_framebuffer(mbi) != 0){
	    return -1;
	}

	/*
	 * Count frames that remain available after processing
	 * all available and reserved memory-map entries.
	 */
	for(uint32_t frame = 0; frame < MAX_PHYSICAL_FRAMES; frame++){

	    if(!frame_is_used(frame)){
	        available_frames++;
	    }
	}

	return 0;
}

/* Return the total number of physical frames tracked by the PMM. */
uint32_t pmm_get_total_frames(void){
    return total_frames;
}

/* Return the number of frames currently marked as occupied. */
uint32_t pmm_get_used_frames(void){
    return used_frames;
}

/* Return the number of frames currently marked as free. */
uint32_t pmm_get_free_frames(void){
    return total_frames - used_frames;
}

/* Return the number of usable frames reported by the memory map. */
uint32_t pmm_get_available_frames(void){
    return available_frames;
}

/* allocate frames using 0 or 1 bit */
uint32_t pmm_alloc_frame(void){

    /* Search every bitmap word for a free frame. */
    for(uint32_t word = 0; word < BITMAP_WORDS; word++){

        /* Skip words where all 32 frames are occupied. */
        if(frame_bitmap[word] == 0xFFFFFFFF){
            continue;
        }

        /* Search individual bits in this word. */
        for(uint32_t bit = 0; bit < 32; bit++){

            uint32_t mask = 1u << bit;

            /* A zero bit represents a free frame. */
            if(!(frame_bitmap[word] & mask)){

                uint32_t frame = word * 32 + bit;

                /* Mark the frame as occupied. */
                frame_bitmap[word] |= mask;

                /* Track frames dynamically allocated by pmm_alloc_frame(), allowing us to distinguish them from reserved frames. */
                allocation_bitmap[word] |= mask;
                used_frames++;

                /* Return its physical address. */
                return frame << FRAME_SHIFT;
            }
        }
    }

    /* No free physical frame was found. */
    return 0;
}

int pmm_free_frame(uint32_t physical_address){

    /* Reject the null physical address. */
    if(physical_address == 0){
        return -1;
    }

    /* Physical addresses must be frame-aligned. */
    if(physical_address % FRAME_SIZE != 0){
        return -1;
    }

    /* Convert physical address into a frame number. */
    uint32_t frame = physical_address >> FRAME_SHIFT;

    /* Reject frames outside our tracked range. */
    if(frame >= MAX_PHYSICAL_FRAMES){
        return -1;
    }

    /* Calculate the bitmap word containing this frame. */
    uint32_t word_index = frame / 32;

    /* Calculate the bit position within that word. */
    uint32_t bit_position = frame % 32;

    /* Create a mask targeting this frame's bit. */
    uint32_t mask = 1u << bit_position;

    /* Reject frames that were not dynamically allocated by the PMM. */
    if(!(allocation_bitmap[word_index] & mask)){
        return -1;
    }

    /* Ensure the frame is still marked as occupied. */
    if(!(frame_bitmap[word_index] & mask)){
        return -1;
    }

    /* Clear the dynamic allocation record. */
    allocation_bitmap[word_index] &= ~mask;

    /* Mark the physical frame as free. */
    frame_bitmap[word_index] &= ~mask;

    /* Update the number of occupied frames. */
    used_frames--;

    return 0;
}
