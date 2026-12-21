#include "heap.h"
#include "pmm.h"
#include "paging.h"
#include "cpu.h"
#include "../drivers/log.h"

#include <stdint.h>

/* Heap configuration. */
#define HEAP_START       0xD0000000u
#define HEAP_MAX_SIZE    0x01000000u //maximum virtual capacity is 16MIB.

/* Heap block configuration. */
#define HEAP_ALIGNMENT  8u
#define HEAP_BLOCK_MAGIC 0x48454150u

/* Internal representation of a heap block. */
typedef struct heap_block {

    uint32_t size;
    uint32_t magic;
    uint32_t is_free;
    uint32_t padding;

    struct heap_block *prev;
    struct heap_block *next;

} heap_block_t;

#define HEAP_MAX_BLOCKS \
    (HEAP_MAX_SIZE / (sizeof(heap_block_t) + HEAP_ALIGNMENT))

/* First block in the heap's linked list. */
static heap_block_t *heap_head = 0;

/* Current number of mapped heap pages. */
static uint32_t heap_page_count = 0;

/* Current heap capacity in bytes. */
static uint32_t heap_capacity = 0;

/* Last block in the heap's linked list. */
static heap_block_t *heap_tail = 0;

/* initialization of the kernel heap */
static int heap_init_unlocked(void){

    /* Prevent accidental reinitialization. */
    if (heap_head != 0) {
        return -1;
    }

    /* Request one physical frame from PMM. */
    uint32_t physical_address = pmm_alloc_frame();

    if (physical_address == 0) {
        return -1;
    }

    /* Map the physical frame into our heap region. */
    if (paging_map_page(HEAP_START, physical_address, PAGE_WRITABLE) != 0) {
        /* Return the frame if mapping fails. */
        pmm_free_frame(physical_address);
        return -1;
    }

    /* Access the newly mapped virtual page. */
    uint8_t *page = (uint8_t *)HEAP_START;

    /* Clear all 4096 bytes of the page. */
    for (uint32_t i = 0; i < PAGE_SIZE; i++) {
        page[i] = 0;
    }

    /* Place the first block header at the page start. */
    heap_head = (heap_block_t *)HEAP_START;

    /* Initialize the first free block. */
    heap_head->size = PAGE_SIZE - sizeof(heap_block_t);
    heap_head->magic = HEAP_BLOCK_MAGIC;
    heap_head->is_free = 1;
    heap_head->padding = 0;

    heap_head->prev = 0;
    heap_head->next = 0;

    heap_tail = heap_head;

    heap_page_count = 1;
    heap_capacity = PAGE_SIZE;

    return 0;
}

static int heap_align_size(uint32_t size, uint32_t *aligned_size) {

    if (aligned_size == 0 || size == 0) {
        return -1;
    }

    if (size > UINT32_MAX - (HEAP_ALIGNMENT - 1)) {
        return -1;
    }

    *aligned_size =
        (size + (HEAP_ALIGNMENT - 1)) & ~(HEAP_ALIGNMENT - 1);

    return 0;
}

static int heap_block_address_valid(heap_block_t *block) {

    uintptr_t address = (uintptr_t)block;
    uintptr_t heap_end = (uintptr_t)HEAP_START + heap_capacity;

    /* The header must begin inside the heap. */
    if (address < HEAP_START || address >= heap_end) {
        return 0;
    }

    /* The complete header must fit inside the heap. */
    if (heap_end - address < sizeof(heap_block_t)) {
        return 0;
    }

    /* Heap blocks must have 8-byte alignment. */
    if (address & (HEAP_ALIGNMENT - 1)) {
        return 0;
    }

    return 1;
}

static int heap_block_size_valid(heap_block_t *block) {

    uintptr_t address = (uintptr_t)block;
    uintptr_t heap_end = (uintptr_t)HEAP_START + heap_capacity;

    /* The header must already be valid. */
    if (!heap_block_address_valid(block)) {
        return 0;
    }

    /* Calculate the space remaining after the header. */
    uintptr_t available = heap_end - address - sizeof(heap_block_t);

    /* The payload must fit entirely inside the heap. */
    if (block->size > available) {
        return 0;
    }

    /* Payload sizes must preserve 8-byte alignment. */
    if (block->size & (HEAP_ALIGNMENT - 1)) {
        return 0;
    }

    return 1;
}


/* ---------------------------------------------------------
   HEAP INTEGRITY VALIDATION
   --------------------------------------------------------- */

static int heap_validate_unlocked(void){

    /* Basic heap state checks. */
    if (heap_head == 0 || heap_tail == 0) {
        return -1;
    }

    if (heap_capacity == 0 ||
        heap_capacity > HEAP_MAX_SIZE ||
        (heap_capacity % PAGE_SIZE) != 0) {
        return -1;
    }

    if (heap_page_count != heap_capacity / PAGE_SIZE) {
        return -1;
    }

    uintptr_t heap_start = (uintptr_t)HEAP_START;
    uintptr_t heap_end = heap_start + heap_capacity;

    /* The first block must begin at the heap's start. */
    if ((uintptr_t)heap_head != heap_start) {
        return -1;
    }

    if (!heap_block_size_valid(heap_head)) {
        return -1;
    }

    if (heap_head->prev != 0) {
        return -1;
    }

    uintptr_t expected_address = heap_start;

    heap_block_t *previous = 0;
    heap_block_t *current = heap_head;

    uint32_t blocks_checked = 0;

    while (current != 0) {

        /* Protect against corrupted or cyclic linked lists. */
        blocks_checked++;

        if (blocks_checked > HEAP_MAX_BLOCKS) {
            return -1;
        }

        /* Validate the block's location and payload size. */
        if (!heap_block_size_valid(current)) {
            return -1;
        }

        /* Blocks must occupy the heap continuously. */
        if ((uintptr_t)current != expected_address) {
            return -1;
        }

        /* Validate metadata. */
        if (current->magic != HEAP_BLOCK_MAGIC) {
            return -1;
        }

        if (current->is_free > 1u) {
            return -1;
        }

        /* Validate backward links. */
        if (current->prev != previous) {
            return -1;
        }

        /*
         * Adjacent free blocks indicate failed coalescing.
         * Our allocator should always merge them.
         */
        if (previous != 0 &&
            previous->is_free &&
            current->is_free) {
            return -1;
        }

        /*
         * Calculate where the next block must begin:
         *
         * current header + current payload.
         */
        uintptr_t next_address =
            (uintptr_t)current +
            sizeof(heap_block_t) +
            current->size;

        if (next_address > heap_end) {
            return -1;
        }

        /* Validate the forward link. */
        if (current->next != 0) {

            if (!heap_block_address_valid(current->next)) {
                return -1;
            }

            if ((uintptr_t)current->next != next_address) {
                return -1;
            }

        } else {

            /* The final block must be the recorded tail. */
            if (current != heap_tail) {
                return -1;
            }

            /* The final block must end exactly at heap_end. */
            if (next_address != heap_end) {
                return -1;
            }
        }

        previous = current;
        expected_address = next_address;
        current = current->next;
    }

    /* Final head/tail and coverage checks. */
    if (previous != heap_tail) {
        return -1;
    }

    if (heap_tail->next != 0) {
        return -1;
    }

    if (expected_address != heap_end) {
        return -1;
    }

    return 0;
}

static int heap_find_free_block(uint32_t size, heap_block_t **result) {

    if (result == 0) {
        return -1;
    }

    *result = 0;

    if (heap_head == 0 || heap_tail == 0) {
        return -1;
    }

    if (!heap_block_size_valid(heap_head) ||
        !heap_block_size_valid(heap_tail)) {
        return -1;
    }

    if (heap_head->magic != HEAP_BLOCK_MAGIC ||
        heap_tail->magic != HEAP_BLOCK_MAGIC) {
        return -1;
    }

    if (heap_head->prev != 0 || heap_tail->next != 0) {
        return -1;
    }

    heap_block_t *current = heap_head;
    heap_block_t *previous = 0;
    heap_block_t *candidate = 0;

    uint32_t blocks_checked = 0;

    while (current != 0) {

        if (++blocks_checked > HEAP_MAX_BLOCKS) {
            return -1;
        }

        /* Validate the current block before reading its metadata. */
        if (!heap_block_size_valid(current)) {
            return -1;
        }

        if (current->magic != HEAP_BLOCK_MAGIC ||
            current->is_free > 1) {
            return -1;
        }

        /* Confirm the backward link. */
        if (current->prev != previous) {
            return -1;
        }

        /* Validate the next block and its relationship. */
        if (current->next != 0) {

            heap_block_t *next = current->next;

            if (!heap_block_size_valid(next)) {
                return -1;
            }

            if (next->magic != HEAP_BLOCK_MAGIC ||
                next->is_free > 1) {
                return -1;
            }

            uintptr_t expected_next =
                (uintptr_t)current +
                sizeof(heap_block_t) +
                current->size;

            if ((uintptr_t)next != expected_next) {
                return -1;
            }

            if (next->prev != current) {
                return -1;
            }
        }

        /*
         * Remember the first suitable block.
         * Do not return until the entire list is validated.
         */
        if (candidate == 0 &&
            current->is_free == 1 &&
            current->size >= size) {
            candidate = current;
        }

        previous = current;
        current = current->next;
    }

    /* The final visited block must be the recorded tail. */
    if (previous != heap_tail) {
        return -1;
    }

    if (candidate != 0) {
        *result = candidate;
        return 0;
    }

    return 1;
}

static void heap_split_block(heap_block_t *block, uint32_t size) {

    /* Ensure enough space remains for another header and payload. */
    if (block->size < size) {
        return;
    }
    
    uint32_t remaining = block->size - size;
    
    if (remaining < sizeof(heap_block_t) + HEAP_ALIGNMENT) {
        return;
    }
    
    /* Calculate where the new block header should begin. */
    uintptr_t new_address = (uintptr_t)block + sizeof(heap_block_t) + size;
    heap_block_t *new_block = (heap_block_t *)new_address;

    /* Initialize the new free block. */
    new_block->size = block->size - size - sizeof(heap_block_t);

    new_block->magic = HEAP_BLOCK_MAGIC;
    new_block->is_free = 1;
    new_block->padding = 0;

    /* Connect the new block to the linked list. */
    new_block->prev = block;
    new_block->next = block->next;

    if (new_block->next != 0) {
        new_block->next->prev = new_block;
    } else {
        heap_tail = new_block;
    }

    block->next = new_block;

    /* Shrink the original block. */
    block->size = size;
}

static int heap_expand(void) {

	/* The heap must already be initialized. */
	if (heap_head == 0 || heap_tail == 0 || heap_capacity == 0) {
	    return -1;
	}
	
	/* Validate the existing tail before accessing its fields. */
	if (!heap_block_size_valid(heap_tail)) {
	    return -1;
	}
	
	if (heap_tail->magic != HEAP_BLOCK_MAGIC) {
	    return -1;
	}
	
	if (heap_tail->next != 0) {
	    return -1;
	}
	
	if (heap_tail->is_free > 1) {
	    return -1;
	}
	
	/* The tail must end exactly at the current heap boundary. */
	uintptr_t tail_end =
	    (uintptr_t)heap_tail +
	    sizeof(heap_block_t) +
	    heap_tail->size;
	
	if (tail_end != (uintptr_t)HEAP_START + heap_capacity) {
	    return -1;
	}

	/* Heap capacity must be page-aligned. */
	if (heap_capacity % PAGE_SIZE != 0) {
	    return -1;
	}
	
	/* Page count and capacity must agree. */
	if (heap_page_count != heap_capacity / PAGE_SIZE) {
	    return -1;
	}
	
	/* The heap must never exceed its configured limit. */
	if (heap_capacity > HEAP_MAX_SIZE) {
	    return -1;
	}

    /* Check whether another page would exceed the heap limit. */
    if (heap_capacity > HEAP_MAX_SIZE - PAGE_SIZE) {
        return -1;
    }

    /* Calculate the next virtual page address. */
    uint32_t virtual_address = HEAP_START + heap_capacity;

    /* Request a physical frame. */
    uint32_t physical_address = pmm_alloc_frame();

    if (physical_address == 0) {
        return -1;
    }

    /* Map the new physical frame into the heap. */
    if (paging_map_page(virtual_address, physical_address, PAGE_WRITABLE) != 0) {

        /* Return the frame if mapping fails. */
        pmm_free_frame(physical_address);

        return -1;
    }

    /* Access and clear the newly mapped page. */
    uint8_t *page = (uint8_t *)virtual_address;

    for (uint32_t i = 0; i < PAGE_SIZE; i++) {
        page[i] = 0;
    }

    /* Extend the last block if it is already free. */
    if (heap_tail->is_free) {

        heap_tail->size += PAGE_SIZE;

    } else {

        /* Otherwise, create a new free block in the new page. */
        heap_block_t *new_block = (heap_block_t *)virtual_address;

        new_block->size = PAGE_SIZE - sizeof(heap_block_t);
        new_block->magic = HEAP_BLOCK_MAGIC;
        new_block->is_free = 1;
        new_block->padding = 0;

        new_block->prev = heap_tail;
        new_block->next = 0;

        heap_tail->next = new_block;
        heap_tail = new_block;
    }

    /* Update heap bookkeeping. */
    heap_page_count++;
    heap_capacity += PAGE_SIZE;

    return 0;
}

static heap_block_t *heap_find_block(void *pointer) {

    if (pointer == 0 || heap_head == 0 || heap_tail == 0) {
        return 0;
    }

    /* Validate the heap endpoints. */
    if (!heap_block_size_valid(heap_head) ||
        !heap_block_size_valid(heap_tail)) {
        return 0;
    }

    if (heap_head->magic != HEAP_BLOCK_MAGIC ||
        heap_tail->magic != HEAP_BLOCK_MAGIC) {
        return 0;
    }

    if (heap_head->prev != 0 || heap_tail->next != 0) {
        return 0;
    }

    heap_block_t *current = heap_head;
    heap_block_t *previous = 0;
    heap_block_t *found = 0;

    uint32_t blocks_checked = 0;

    while (current != 0) {

        /* Prevent excessive traversal or circular lists. */
        if (++blocks_checked > HEAP_MAX_BLOCKS) {
            return 0;
        }

        /* Validate the current block. */
        if (!heap_block_size_valid(current)) {
            return 0;
        }

        if (current->magic != HEAP_BLOCK_MAGIC ||
            current->is_free > 1) {
            return 0;
        }

        /* Verify the backward link. */
        if (current->prev != previous) {
            return 0;
        }

        /* Validate the next block before following it. */
        if (current->next != 0) {

            heap_block_t *next = current->next;

            if (!heap_block_size_valid(next)) {
                return 0;
            }

            if (next->magic != HEAP_BLOCK_MAGIC ||
                next->is_free > 1) {
                return 0;
            }

            uintptr_t expected_next =
                (uintptr_t)current +
                sizeof(heap_block_t) +
                current->size;

            if ((uintptr_t)next != expected_next) {
                return 0;
            }

            if (next->prev != current) {
                return 0;
            }
        }

        /* Check whether this is the exact payload pointer. */
        void *payload =
            (void *)((uintptr_t)current + sizeof(heap_block_t));

        if (payload == pointer) {

            if (current->is_free != 0) {
                return 0;
            }

            found = current;
        }

        previous = current;
        current = current->next;
    }

    /* Confirm that traversal reached the actual tail. */
    if (previous != heap_tail) {
        return 0;
    }

    return found;
}

static void *kmalloc_unlocked(uint32_t size) {

    /* The heap must be initialized before allocation. */
    if (heap_head == 0 || heap_tail == 0) {
        return 0;
    }

    /* Align the requested size. */
    uint32_t aligned_size;

    if (heap_align_size(size, &aligned_size) != 0) {
        return 0;
    }

    /* Reject requests that cannot fit in the entire heap. */
    if (aligned_size > HEAP_MAX_SIZE - sizeof(heap_block_t)) {
        return 0;
    }

    heap_block_t *block = 0;

    /* Search for a suitable block, expanding when necessary. */
    while (block == 0) {
    
        int search_status =
            heap_find_free_block(aligned_size, &block);
    
        /* A suitable block was found. */
        if (search_status == 0) {
            break;
        }
    
        /* The heap structure is invalid. */
        if (search_status < 0) {
            return 0;
        }
    
        /* No suitable block exists; attempt to expand. */
        if (heap_expand() != 0) {
            return 0;
        }
    }

    /* Split the block if sufficient space remains. */
    heap_split_block(block, aligned_size);

    /* Mark the selected block as allocated. */
    block->is_free = 0;

    /* Return the address immediately after the header. */
    return (void *)((uintptr_t)block + sizeof(heap_block_t));
}


static int heap_merge_with_next(heap_block_t *block) {

    /* Validate the current block. */
    if (!heap_block_size_valid(block)) {
        return -1;
    }

    if (block->magic != HEAP_BLOCK_MAGIC ||
        block->is_free != 1) {
        return -1;
    }

    heap_block_t *next = block->next;

    /* No following block means there is nothing to merge. */
    if (next == 0) {
        return 0;
    }

    /* Validate the next block. */
    if (!heap_block_size_valid(next)) {
        return -1;
    }

    if (next->magic != HEAP_BLOCK_MAGIC) {
        return -1;
    }

    /* An allocated next block is a normal situation. */
    if (next->is_free != 1) {
        return 0;
    }

    /* Validate the linked-list relationship. */
    if (next->prev != block) {
        return -1;
    }

    /* Verify that the blocks are adjacent. */
    uintptr_t block_end =
        (uintptr_t)block +
        sizeof(heap_block_t) +
        block->size;

    if (block_end != (uintptr_t)next) {
        return -1;
    }

    /* Validate the block following the one being absorbed. */
    heap_block_t *after = next->next;

    if (after != 0) {

        if (!heap_block_size_valid(after)) {
            return -1;
        }

        if (after->magic != HEAP_BLOCK_MAGIC ||
            after->prev != next) {
            return -1;
        }

    } else {

        if (heap_tail != next) {
            return -1;
        }
    }

    /* All validation is complete. Commit the merge. */
    block->size += sizeof(heap_block_t) + next->size;

    block->next = after;

    if (after != 0) {
        after->prev = block;
    } else {
        heap_tail = block;
    }

    /* Invalidate the absorbed header. */
    next->magic = 0;
    next->prev = 0;
    next->next = 0;

    return 1;
}


static int kfree_unlocked(void *pointer) {

    /* Releasing NULL is a harmless operation. */
    if (pointer == 0) {
        return 0;
    }

    /* Locate and validate the allocation. */
    heap_block_t *block = heap_find_block(pointer);
    
    if (block == 0) {
        return -1;
    }

    /* Reject an already-free block. */
    if (block->is_free != 0) {
        return -1;
    }

    /* Mark this allocation as available. */
    block->is_free = 1;

    /*
     * First merge with the next block, if it is free.
     *
     *  1  = merged
     *  0  = no merge needed
     * -1  = invalid metadata
     */
    int merge_status = heap_merge_with_next(block);

   	if (merge_status < 0) {
   	    return -1;
   	}

    /*
     * Then merge with the previous block, if it is free.
     * The previous block absorbs the current block.
     */
    if (block->prev != 0 && block->prev->is_free == 1) {
    
        heap_block_t *previous = block->prev;
        
        merge_status = heap_merge_with_next(previous);
    
        if (merge_status < 0) {
            return -1;
        }
    
        block = previous;
    }

    return 0;
}

/* Public heap initialization with interrupt protection. */
int heap_init(void) {

    uint32_t interrupt_state = cpu_save_interrupt_state();

    int result = heap_init_unlocked();

    cpu_restore_interrupt_state(interrupt_state);

    return result;
}


/* Public heap allocation with interrupt protection. */
void *kmalloc(uint32_t size) {

    uint32_t interrupt_state = cpu_save_interrupt_state();

    void *pointer = kmalloc_unlocked(size);

    cpu_restore_interrupt_state(interrupt_state);

    return pointer;
}


/* Public heap deallocation with interrupt protection. */
int kfree(void *pointer) {

    uint32_t interrupt_state = cpu_save_interrupt_state();

    int result = kfree_unlocked(pointer);

    cpu_restore_interrupt_state(interrupt_state);

    return result;
}

int heap_validate(void){

    uint32_t interrupt_state = cpu_save_interrupt_state();

    int result = heap_validate_unlocked();

    cpu_restore_interrupt_state(interrupt_state);

    return result;
}

/* Public heap statistics with interrupt protection. */
/* Public heap statistics with interrupt protection. */
int heap_get_stats(heap_stats_t *stats){

    if (stats == 0) {
        return -1;
    }

    uint32_t interrupt_state = cpu_save_interrupt_state();

    /* Refuse to report statistics from a corrupted heap. */
    if (heap_validate_unlocked() != 0) {
        cpu_restore_interrupt_state(interrupt_state);
        return -1;
    }

    heap_stats_t result = {0};

    result.capacity = heap_capacity;

    heap_block_t *current = heap_head;

    while (current != 0) {

        if (current->is_free) {

            result.free_bytes += current->size;

            if (current->size > result.largest_free_block) {
                result.largest_free_block = current->size;
            }

        } else {

            result.allocated_bytes += current->size;
        }

        current = current->next;
    }

    /*
     * Calculate how much additional heap capacity
     * can still be mapped.
     */

    uint32_t remaining_virtual =
        HEAP_MAX_SIZE - heap_capacity;

    uint32_t remaining_pages =
        remaining_virtual / PAGE_SIZE;

    /*
     * The heap starts on a 4 MiB boundary.
     * Its first page table already exists.
     * Reserve frames conservatively for all possible
     * additional page tables.
     */

    uint32_t first_pde =
        HEAP_START / PAGE_SIZE_4MB;

    uint32_t last_pde =
        (HEAP_START + HEAP_MAX_SIZE - 1u) /
        PAGE_SIZE_4MB;

    uint32_t future_page_tables =
        last_pde - first_pde;

    uint32_t free_frames = pmm_get_free_frames();

    uint32_t usable_frames = 0;

    if (free_frames > future_page_tables) {
        usable_frames = free_frames - future_page_tables;
    }

    /*
     * The heap cannot expand beyond either:
     * 1. Its remaining virtual capacity.
     * 2. The available physical frames.
     */

    uint32_t expandable_pages = remaining_pages;

    if (usable_frames < expandable_pages) {
        expandable_pages = usable_frames;
    }

    result.expandable_bytes =
        expandable_pages * PAGE_SIZE;

    /*
     * A new free block may require one block header.
     * Subtract it conservatively from the estimate.
     */

    if (expandable_pages > 0) {
        result.expandable_bytes -= sizeof(heap_block_t);
    }

    *stats = result;

    cpu_restore_interrupt_state(interrupt_state);

    return 0;
}