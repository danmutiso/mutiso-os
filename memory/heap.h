#ifndef HEAP_H
#define HEAP_H

#include <stdint.h>

/* Initialise the kernel heap. */
int heap_init(void);

/* Allocate a block of kernel memory. */
void *kmalloc(uint32_t size);

/* Free a previously allocated block. */
int kfree(void *pointer);

#endif
