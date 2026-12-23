# MyOS Memory Manager 1.0 — Paging

## Implemented

- 32-bit x86 paging is activated at the start of `kernel_main`, before heap and graphics initialisation.
- CPUID is checked for Page Size Extension (PSE) support.
- A 4 KiB-aligned page directory creates 1024 supervisor read/write 4 MiB identity mappings, covering the 32-bit physical address space.
- CR4.PSE is enabled, CR3 receives the page-directory address, and CR0.PG + CR0.WP are enabled.
- `paging_map_page` and `paging_unmap_page` support 4 KiB mappings by splitting a large-page mapping into a page table on demand.
- 16 page-table slots are reserved (up to 64 MiB of address space can be split into 4 KiB mappings).
- `paging_get_physical` translates mapped virtual addresses.
- `invlpg` invalidates the affected TLB entry after a mapping change.

## Important limitations

This is the first paging foundation, not a complete process virtual-memory system. MyOS currently uses one shared identity-mapped address space. There is no physical frame allocator, per-process CR3, demand paging, swap, copy-on-write, or page-fault recovery yet. The initial mapping is supervisor-only.

## Build verification

Run:

```sh
make clean
make -j2
make check
```

The build and all static checks passed during implementation. Runtime boot testing still needs to be performed in QEMU or Bochs on the target machine.

## Buddy Allocator 1.0

The project now also includes a physical-page Buddy Allocator. It uses only usable Multiboot memory-map regions, reserves the kernel/boot data/framebuffer and an 8 MiB early-heap window, and supports contiguous aligned allocations of `2^order` 4 KiB pages. See `BUDDY-ALLOCATOR-1.0.md` and `BUDDY-BUILD-REPORT.md`.
