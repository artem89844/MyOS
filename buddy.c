#include "buddy.h"
#include "myos/multiboot.h"
#include <stddef.h>

#define FRAME_COUNT       1048576u
#define FRAME_MASK        (FRAME_COUNT - 1u)
#define MEMORY_MAP_FLAG   (1u << 6)
#define MODULES_FLAG      (1u << 3)
#define AVAILABLE_TYPE    1u
#define HEAP_RESERVED     (8u * 1024u * 1024u)
#define STATE_RESERVED    ((int8_t)-1)
#define STATE_ALLOCATED_BASE ((int8_t)-32)
#define STATE_TAIL        ((int8_t)-3)
#define NO_BLOCK          0u

/* One byte per 4 KiB frame: 1 MiB covers the 32-bit physical address space. */
static int8_t frame_state[FRAME_COUNT];
static uint32_t free_list[BUDDY_MAX_ORDER + 1u];
static unsigned int free_pages_count;
static unsigned int allocated_pages_count;
static int allocator_ready;

/* Intrusive links live inside free physical pages; all RAM is identity mapped. */
typedef struct free_node {
    uint32_t previous;
    uint32_t next;
} free_node_t;

typedef struct __attribute__((packed)) mmap_entry {
    uint32_t size;
    uint64_t address;
    uint64_t length;
    uint32_t type;
} mmap_entry_t;

typedef struct __attribute__((packed)) multiboot_module {
    uint32_t start;
    uint32_t end;
    uint32_t string;
    uint32_t reserved;
} multiboot_module_t;

extern unsigned char kernel_end;

static free_node_t* node_at(uint32_t frame) {
    return (free_node_t*)(uintptr_t)(frame * BUDDY_PAGE_SIZE);
}

static void set_block_state(uint32_t first, unsigned int order, int8_t state) {
    uint32_t count = 1u << order;
    uint32_t i;
    frame_state[first] = state;
    for (i = 1u; i < count; ++i) frame_state[first + i] = STATE_TAIL;
}

static void list_add(uint32_t first, unsigned int order) {
    free_node_t* node = node_at(first);
    uint32_t old_head = free_list[order];
    node->previous = NO_BLOCK;
    node->next = old_head;
    if (old_head) node_at(old_head)->previous = first;
    free_list[order] = first;
}

static void list_remove(uint32_t first, unsigned int order) {
    free_node_t* node = node_at(first);
    if (node->previous) node_at(node->previous)->next = node->next;
    else free_list[order] = node->next;
    if (node->next) node_at(node->next)->previous = node->previous;
    node->previous = NO_BLOCK;
    node->next = NO_BLOCK;
}

static void add_free_block(uint32_t first, unsigned int order) {
    set_block_state(first, order, (int8_t)order);
    list_add(first, order);
    free_pages_count += 1u << order;
}

static void mark_available_range(uint64_t address, uint64_t length) {
    uint64_t end, first, last, frame;
    if (!length || address >= 0x100000000ULL) return;
    end = address + length;
    if (end < address) end = 0x100000000ULL;
    if (end > 0x100000000ULL) end = 0x100000000ULL;
    first = (address + BUDDY_PAGE_SIZE - 1u) / BUDDY_PAGE_SIZE;
    last = end / BUDDY_PAGE_SIZE;
    if (last > FRAME_COUNT) last = FRAME_COUNT;
    for (frame = first; frame < last; ++frame) frame_state[(uint32_t)frame] = 0;
}

static void reserve_range(uint64_t address, uint64_t length) {
    uint64_t end, first, last, frame;
    if (!length || address >= 0x100000000ULL) return;
    end = address + length;
    if (end < address || end > 0x100000000ULL) end = 0x100000000ULL;
    first = address / BUDDY_PAGE_SIZE;
    last = (end + BUDDY_PAGE_SIZE - 1u) / BUDDY_PAGE_SIZE;
    if (last > FRAME_COUNT) last = FRAME_COUNT;
    for (frame = first; frame < last; ++frame) frame_state[(uint32_t)frame] = STATE_RESERVED;
}

static void reserve_c_string(uint32_t address) {
    uint32_t length = 0;
    const char* text;
    if (!address) return;
    text = (const char*)(uintptr_t)address;
    while (length < 4096u && text[length]) ++length;
    reserve_range(address, (uint64_t)length + 1u);
}

static void build_free_lists(void) {
    uint32_t frame = 0;
    while (frame < FRAME_COUNT) {
        uint32_t run_start;
        uint32_t run_end;
        if (frame_state[frame] != 0) {
            ++frame;
            continue;
        }
        run_start = frame;
        while (frame < FRAME_COUNT && frame_state[frame] == 0) ++frame;
        run_end = frame;
        frame = run_start;
        while (frame < run_end) {
            unsigned int order = BUDDY_MAX_ORDER;
            uint32_t remaining = run_end - frame;
            while (order && ((frame & ((1u << order) - 1u)) != 0u ||
                             (1u << order) > remaining)) --order;
            add_free_block(frame, order);
            frame += 1u << order;
        }
    }
}

int buddy_init(const void* multiboot_info) {
    const multiboot_info_t* mbi = (const multiboot_info_t*)multiboot_info;
    uint32_t offset = 0;
    uint32_t kernel_limit = (uint32_t)(uintptr_t)&kernel_end;
    uint32_t i;

    allocator_ready = 0;
    free_pages_count = 0;
    allocated_pages_count = 0;
    for (i = 0; i <= BUDDY_MAX_ORDER; ++i) free_list[i] = NO_BLOCK;
    for (i = 0; i < FRAME_COUNT; ++i) frame_state[i] = STATE_RESERVED;
    if (!mbi) return 0;

    if ((mbi->flags & MEMORY_MAP_FLAG) && mbi->mmap_addr && mbi->mmap_length >= 4u) {
        while (offset <= mbi->mmap_length - 4u) {
            const mmap_entry_t* entry =
                (const mmap_entry_t*)(uintptr_t)(mbi->mmap_addr + offset);
            uint32_t record_size;
            if (entry->size < 20u || entry->size > mbi->mmap_length - offset - 4u) break;
            record_size = entry->size + 4u;
            if (entry->type == AVAILABLE_TYPE)
                mark_available_range(entry->address, entry->length);
            offset += record_size;
        }
    } else {
        /* Without a valid mmap, do not guess which physical ranges are usable. */
        return 0;
    }

    /* Low memory, the loaded kernel, and the early heap are never page frames. */
    reserve_range(0, 0x100000u);
    reserve_range(0x100000u, kernel_limit > 0x100000u ? kernel_limit - 0x100000u : 0u);
    reserve_range(kernel_limit, HEAP_RESERVED);

    /* Keep all Multiboot structures and module payloads out of the free lists. */
    reserve_range((uint32_t)(uintptr_t)mbi, sizeof(*mbi));
    reserve_range(mbi->mmap_addr, mbi->mmap_length);
    if (mbi->flags & (1u << 2)) reserve_c_string(mbi->cmdline);
    if (mbi->flags & (1u << 9)) reserve_c_string(mbi->boot_loader_name);
    if (mbi->drives_addr && mbi->drives_length)
        reserve_range(mbi->drives_addr, mbi->drives_length);
    if (mbi->flags & (1u << 11)) {
        if (mbi->vbe_control_info) reserve_range(mbi->vbe_control_info, 512u);
        if (mbi->vbe_mode_info) reserve_range(mbi->vbe_mode_info, 256u);
    }
    if ((mbi->flags & MODULES_FLAG) && mbi->mods_addr && mbi->mods_count < 4096u) {
        const multiboot_module_t* modules =
            (const multiboot_module_t*)(uintptr_t)mbi->mods_addr;
        reserve_range(mbi->mods_addr, (uint64_t)mbi->mods_count * sizeof(*modules));
        for (i = 0; i < mbi->mods_count; ++i) {
            if (modules[i].end >= modules[i].start)
                reserve_range(modules[i].start,
                              (uint64_t)modules[i].end - modules[i].start);
            if (modules[i].string) reserve_range(modules[i].string, 4096u);
        }
    }

    /* The framebuffer is device memory, not allocatable system RAM. */
    if (mbi->framebuffer_addr && mbi->framebuffer_pitch && mbi->framebuffer_height) {
        uint64_t fb_size = (uint64_t)mbi->framebuffer_pitch * mbi->framebuffer_height;
        reserve_range(mbi->framebuffer_addr, fb_size);
    }

    build_free_lists();
    allocator_ready = free_pages_count != 0u;
    return allocator_ready;
}

int buddy_is_initialized(void) {
    return allocator_ready;
}

uint32_t buddy_alloc(unsigned int order) {
    unsigned int found;
    uint32_t frame;
    if (!allocator_ready || order > BUDDY_MAX_ORDER) return 0;
    for (found = order; found <= BUDDY_MAX_ORDER; ++found) {
        if (free_list[found]) break;
    }
    if (found > BUDDY_MAX_ORDER) return 0;

    frame = free_list[found];
    list_remove(frame, found);
    while (found > order) {
        uint32_t upper;
        --found;
        upper = frame + (1u << found);
        set_block_state(frame, found, (int8_t)found);
        add_free_block(upper, found);
        free_pages_count -= 1u << found;
    }
    set_block_state(frame, order, (int8_t)(STATE_ALLOCATED_BASE - (int8_t)order));
    free_pages_count -= 1u << order;
    allocated_pages_count += 1u << order;
    return frame * BUDDY_PAGE_SIZE;
}

int buddy_free(uint32_t physical_address, unsigned int order) {
    uint32_t frame;
    unsigned int current_order;
    if (!allocator_ready || order > BUDDY_MAX_ORDER ||
        (physical_address & (BUDDY_PAGE_SIZE - 1u))) return 0;
    frame = physical_address / BUDDY_PAGE_SIZE;
    if (frame >= FRAME_COUNT || frame_state[frame] != (int8_t)(STATE_ALLOCATED_BASE - (int8_t)order) ||
        (frame & ((1u << order) - 1u)) != 0u) return 0;

    allocated_pages_count -= 1u << order;
    current_order = order;
    while (current_order < BUDDY_MAX_ORDER) {
        uint32_t buddy = frame ^ (1u << current_order);
        if (buddy >= FRAME_COUNT || frame_state[buddy] != (int8_t)current_order) break;
        list_remove(buddy, current_order);
        if (buddy < frame) frame = buddy;
        ++current_order;
    }
    set_block_state(frame, current_order, (int8_t)current_order);
    list_add(frame, current_order);
    free_pages_count += 1u << order;
    return 1;
}

unsigned int buddy_free_pages(void) {
    return free_pages_count;
}

unsigned int buddy_allocated_pages(void) {
    return allocated_pages_count;
}

unsigned int buddy_largest_free_order(void) {
    unsigned int order = BUDDY_MAX_ORDER + 1u;
    if (!allocator_ready) return 0;
    while (order && !free_list[order - 1u]) --order;
    return order ? order - 1u : 0u;
}
