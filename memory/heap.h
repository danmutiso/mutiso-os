#ifndef HEAP_H
#define HEAP_H

#include <stdint.h>

/* Current heap statistics. */
typedef struct {
    uint32_t capacity;
    uint32_t allocated_bytes;
    uint32_t free_bytes;
    uint32_t largest_free_block;
    uint32_t expandable_bytes;
} heap_stats_t;

/* Initialise the kernel heap. */
int heap_init(void);

/* Allocate a block of kernel memory. */
void *kmalloc(uint32_t size);

/* Free a previously allocated block. */
int kfree(void *pointer);

/* Validate heap metadata and free-list structure. */
int heap_validate(void);

/* Retrieve current heap statistics. */
int heap_get_stats(heap_stats_t *stats);

#endif
