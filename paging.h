#ifndef MYOS_PAGING_H
#define MYOS_PAGING_H

#include <stdint.h>

#define PAGE_SIZE       4096u
#define PAGE_PRESENT    0x001u
#define PAGE_WRITABLE   0x002u
#define PAGE_USER       0x004u
#define PAGE_WRITE_THROUGH 0x008u
#define PAGE_CACHE_DISABLE 0x010u

/* Starts 32-bit identity-mapped paging (4 MiB pages, supervisor-only). */
int paging_init(void);
int paging_is_enabled(void);

/* Map/unmap one 4 KiB page. Addresses must be page-aligned. */
int paging_map_page(uint32_t virtual_address, uint32_t physical_address,
                    uint32_t flags);
int paging_unmap_page(uint32_t virtual_address);
uint32_t paging_get_physical(uint32_t virtual_address);
unsigned int paging_free_table_count(void);

#endif
