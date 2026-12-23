# MyOS Buddy Allocator 1.0

This phase adds a physical-page allocator on top of the existing 32-bit x86 paging foundation.

## Implementation

- Uses the Multiboot v1 memory map and only accepts entries with `type == 1`.
- Manages 4 KiB frames below the 4 GiB non-PAE address limit.
- Uses a buddy system with orders 0 through 20 (4 KiB through 4 GiB).
- Keeps one byte of metadata per possible frame and stores free-list links inside free pages.
- Reserves low memory, the loaded kernel, an 8 MiB early-heap window, Multiboot information, the memory map, module descriptors and payloads, module strings, and the framebuffer range.
- Coalesces adjacent free buddies on release.
- The allocator returns physical addresses. They are directly accessible because the current kernel uses an identity-mapped address space.

## API

`mm/buddy.h` exposes `buddy_init`, `buddy_alloc`, `buddy_free`, and page-count diagnostics.

`buddy_alloc(order)` allocates `2^order` contiguous, naturally aligned pages. `buddy_free(address, order)` releases the same block. Address zero is reserved and is also the failure return value.

## Current limitations

This is a physical frame allocator, not a per-process virtual-memory manager. MyOS still has one shared address space. There is no frame reclaim, page-fault recovery, demand paging, swap, copy-on-write, or user/kernel isolation. The allocator intentionally requires a valid Multiboot memory map; it does not guess usable ranges from `mem_upper` alone.
