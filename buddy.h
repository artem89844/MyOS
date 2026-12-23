#ifndef MYOS_BUDDY_H
#define MYOS_BUDDY_H

#include <stdint.h>

#define BUDDY_PAGE_SIZE 4096u
#define BUDDY_MAX_ORDER 20u /* 2^20 pages = 4 GiB */

/* Build the physical-page allocator from the Multiboot v1 memory map. */
int buddy_init(const void* multiboot_info);
int buddy_is_initialized(void);

/* Allocate/free a naturally aligned block containing 2^order pages.
   The returned value is a 32-bit physical address (identity mapped by MyOS). */
uint32_t buddy_alloc(unsigned int order);
int buddy_free(uint32_t physical_address, unsigned int order);

unsigned int buddy_free_pages(void);
unsigned int buddy_allocated_pages(void);
unsigned int buddy_largest_free_order(void);

#endif
