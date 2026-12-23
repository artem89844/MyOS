#include "paging.h"
#include <stddef.h>

#define PAGE_DIRECTORY_ENTRIES 1024u
#define PAGE_TABLE_ENTRIES     1024u
#define LARGE_PAGE_SIZE        0x400000u
#define PDE_PRESENT            0x001u
#define PDE_WRITABLE           0x002u
#define PDE_USER               0x004u
#define PDE_LARGE              0x080u
#define PAGE_TABLE_POOL_COUNT  16u
#define ADDRESS_MASK           0xFFFFF000u
#define LARGE_ADDRESS_MASK     0xFFC00000u

/* 4 MiB identity mappings cover the complete 32-bit physical address space. */
static uint32_t page_directory[PAGE_DIRECTORY_ENTRIES]
    __attribute__((aligned(4096)));

/* Large pages are split on demand when a 4 KiB mapping is requested. */
static uint32_t page_table_pool[PAGE_TABLE_POOL_COUNT][PAGE_TABLE_ENTRIES]
    __attribute__((aligned(4096)));
static int page_table_owner[PAGE_TABLE_POOL_COUNT];
static int paging_active;

static inline void invalidate_page(uint32_t address) {
    __asm__ volatile ("invlpg (%0)" : : "r"((void*)(uintptr_t)address) : "memory");
}

static inline uint32_t read_cr0(void) {
    uint32_t value;
    __asm__ volatile ("mov %%cr0, %0" : "=r"(value));
    return value;
}

static inline uint32_t read_cr4(void) {
    uint32_t value;
    __asm__ volatile ("mov %%cr4, %0" : "=r"(value));
    return value;
}

static inline void write_cr0(uint32_t value) {
    __asm__ volatile ("mov %0, %%cr0" : : "r"(value) : "memory");
}

static inline void write_cr3(uint32_t value) {
    __asm__ volatile ("mov %0, %%cr3" : : "r"(value) : "memory");
}

static inline void write_cr4(uint32_t value) {
    __asm__ volatile ("mov %0, %%cr4" : : "r"(value) : "memory");
}

static int cpu_supports_pse(void) {
    uint32_t before, after, eax = 1u, ebx, ecx, edx;
    __asm__ volatile ("pushfl; popl %0" : "=r"(before));
    after = before ^ (1u << 21);
    __asm__ volatile ("pushl %0; popfl" : : "r"(after) : "cc");
    __asm__ volatile ("pushfl; popl %0" : "=r"(after));
    __asm__ volatile ("pushl %0; popfl" : : "r"(before) : "cc");
    if (!((before ^ after) & (1u << 21))) return 0;
    __asm__ volatile ("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    return (edx & (1u << 3)) != 0u;
}

static int find_table_slot(uint32_t directory_index) {
    unsigned int i;
    for (i = 0; i < PAGE_TABLE_POOL_COUNT; ++i) {
        if (page_table_owner[i] == (int)directory_index) return (int)i;
    }
    return -1;
}

static int create_page_table(uint32_t directory_index) {
    unsigned int slot, i;
    uint32_t base = directory_index * LARGE_PAGE_SIZE;

    for (slot = 0; slot < PAGE_TABLE_POOL_COUNT; ++slot) {
        if (page_table_owner[slot] == -1) break;
    }
    if (slot == PAGE_TABLE_POOL_COUNT) return -1;

    /* Preserve the previous 4 MiB identity mapping when splitting the PDE. */
    for (i = 0; i < PAGE_TABLE_ENTRIES; ++i) {
        page_table_pool[slot][i] = (base + i * PAGE_SIZE) |
                                    PAGE_PRESENT | PAGE_WRITABLE;
    }
    page_table_owner[slot] = (int)directory_index;
    page_directory[directory_index] =
        ((uint32_t)(uintptr_t)&page_table_pool[slot][0] & ADDRESS_MASK) |
        PDE_PRESENT | PDE_WRITABLE;
    write_cr3((uint32_t)(uintptr_t)page_directory);
    return (int)slot;
}

int paging_init(void) {
    unsigned int i;
    uint32_t cr4;

    if (paging_active) return 1;
    if (!cpu_supports_pse()) return 0;

    for (i = 0; i < PAGE_TABLE_POOL_COUNT; ++i) page_table_owner[i] = -1;

    /* Each PDE maps one aligned 4 MiB region: 1024 entries map 4 GiB. */
    for (i = 0; i < PAGE_DIRECTORY_ENTRIES; ++i) {
        page_directory[i] = (i * LARGE_PAGE_SIZE) |
                            PDE_PRESENT | PDE_WRITABLE | PDE_LARGE;
    }

    /* PSE is required for 4 MiB pages. It is supported by modern x86 CPUs. */
    cr4 = read_cr4();
    write_cr4(cr4 | (1u << 4));
    write_cr3((uint32_t)(uintptr_t)page_directory);

    /* Enable paging and supervisor write protection (CR0.PG + CR0.WP). */
    write_cr0(read_cr0() | (1u << 31) | (1u << 16));
    paging_active = 1;
    return 1;
}

int paging_is_enabled(void) {
    return paging_active && ((read_cr0() & (1u << 31)) != 0u);
}

int paging_map_page(uint32_t virtual_address, uint32_t physical_address,
                    uint32_t flags) {
    uint32_t directory_index, table_index, pde;
    int slot;

    if (!paging_is_enabled() || (virtual_address & (PAGE_SIZE - 1u)) ||
        (physical_address & (PAGE_SIZE - 1u))) return 0;

    directory_index = virtual_address >> 22;
    table_index = (virtual_address >> 12) & 0x3FFu;
    pde = page_directory[directory_index];

    if (pde & PDE_LARGE) {
        slot = create_page_table(directory_index);
        if (slot < 0) return 0;
    } else {
        slot = find_table_slot(directory_index);
        if (slot < 0) return 0; /* Do not modify tables not owned by this manager. */
    }

    page_table_pool[slot][table_index] = (physical_address & ADDRESS_MASK) |
                                         (flags & 0xFFFu) | PAGE_PRESENT;
    if (flags & PAGE_USER) page_directory[directory_index] |= PDE_USER;
    invalidate_page(virtual_address);
    return 1;
}

int paging_unmap_page(uint32_t virtual_address) {
    uint32_t directory_index, table_index, pde;
    int slot;

    if (!paging_is_enabled() || (virtual_address & (PAGE_SIZE - 1u))) return 0;
    directory_index = virtual_address >> 22;
    table_index = (virtual_address >> 12) & 0x3FFu;
    pde = page_directory[directory_index];
    if (!(pde & PDE_PRESENT)) return 0;
    if (pde & PDE_LARGE) {
        slot = create_page_table(directory_index);
        if (slot < 0) return 0;
    } else {
        slot = find_table_slot(directory_index);
        if (slot < 0) return 0;
    }
    page_table_pool[slot][table_index] = 0;
    invalidate_page(virtual_address);
    return 1;
}

uint32_t paging_get_physical(uint32_t virtual_address) {
    uint32_t directory_index, table_index, pde, pte;
    int slot;

    if (!paging_is_enabled()) return 0;
    directory_index = virtual_address >> 22;
    table_index = (virtual_address >> 12) & 0x3FFu;
    pde = page_directory[directory_index];
    if (!(pde & PDE_PRESENT)) return 0;

    if (pde & PDE_LARGE) {
        return (pde & LARGE_ADDRESS_MASK) | (virtual_address & 0x3FFFFFu);
    }
    slot = find_table_slot(directory_index);
    if (slot < 0) return 0;
    pte = page_table_pool[slot][table_index];
    if (!(pte & PAGE_PRESENT)) return 0;
    return (pte & ADDRESS_MASK) | (virtual_address & (PAGE_SIZE - 1u));
}

unsigned int paging_free_table_count(void) {
    unsigned int i, free_count = 0;
    for (i = 0; i < PAGE_TABLE_POOL_COUNT; ++i) {
        if (page_table_owner[i] == -1) ++free_count;
    }
    return free_count;
}
