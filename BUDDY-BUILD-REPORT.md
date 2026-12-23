# MyOS Buddy Allocator 1.0 — Build Report

## Changes

- Added `mm/buddy.c` and `mm/buddy.h`.
- Added physical frame allocation for 4 KiB pages using buddy orders 0–20.
- Initialised available frames only from Multiboot v1 memory-map entries with `type == 1`.
- Reserved low memory, the loaded kernel, the early heap window, Multiboot info/map, command line and bootloader strings, drives data, module descriptors and payloads, VBE structures, and framebuffer memory.
- Added coalescing on free and validation of allocation order/alignment.
- Bounded the existing early heap to an 8 MiB reserved region to prevent overlap with Buddy-managed pages.
- Initialised Buddy after Paging and before the heap.
- Added `tools/check_buddy.py` and updated documentation.

## Verification performed

- `make clean` — passed.
- `make -j2` — passed with no compiler warnings.
- `make check` — passed, including the new Buddy static regression checks.
- `file kernel.bin` — reports ELF32, Intel 80386, statically linked.
- `nm -u kernel.bin` — no undefined symbols.
- Updated `iso/boot/kernel.bin` from the newly built kernel.

## Not verified here

`qemu-system-i386` is not installed in the build environment, so this report does not claim a fresh runtime boot test. Boot the generated ISO in QEMU or VirtualBox before treating the new allocator as runtime-validated.
