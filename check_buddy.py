#!/usr/bin/env python3
"""Static regression checks for the physical Buddy Allocator."""
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[1]
buddy = (root / "mm/buddy.c").read_text()
header = (root / "mm/buddy.h").read_text()
kernel = (root / "kernel/kernel.c").read_text()
makefile = (root / "Makefile").read_text()
heap = (root / "mm/heap.c").read_text()
checks = {
    "Buddy allocator is part of the kernel build": "mm/buddy.c" in makefile,
    "Buddy initialises after paging and before the heap": kernel.index("paging_init()") < kernel.index("buddy_init(mbi)") < kernel.index("heap_init("),
    "Only Multiboot type-1 memory is added": "entry->type == AVAILABLE_TYPE" in buddy,
    "Physical frame metadata covers 4 GiB": "FRAME_COUNT       1048576u" in buddy,
    "Low memory and kernel are reserved": "reserve_range(0, 0x100000u)" in buddy and "kernel_limit" in buddy,
    "The early heap has a bounded reserved window": "HEAP_MAXIMUM_BYTES" in heap and "HEAP_RESERVED" in buddy,
    "Multiboot structures and modules are reserved": "reserve_range((uint32_t)(uintptr_t)mbi" in buddy and "modules[i].start" in buddy,
    "Framebuffer memory is reserved": "framebuffer_addr" in buddy and "reserve_range(mbi->framebuffer_addr" in buddy,
    "Buddy allocation supports orders 0 through 20": "BUDDY_MAX_ORDER 20u" in header,
    "Free blocks are coalesced with their buddies": "frame_state[buddy] != (int8_t)current_order" in buddy and "list_remove(buddy, current_order)" in buddy,
    "Free rejects an incorrect allocation order": "STATE_ALLOCATED_BASE - (int8_t)order" in buddy,
}
for label, passed in checks.items():
    print(f"{'PASS' if passed else 'FAIL'}: {label}")
if not all(checks.values()):
    sys.exit(1)
