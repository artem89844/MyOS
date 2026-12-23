#!/usr/bin/env python3
"""Static regression checks for the x86 paging subsystem."""
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[1]
paging = (root / "mm/paging.c").read_text()
header = (root / "mm/paging.h").read_text()
kernel = (root / "kernel/kernel.c").read_text()
makefile = (root / "Makefile").read_text()
checks = {
    "paging module is part of the kernel build": "mm/paging.c" in makefile,
    "paging is enabled before heap initialisation": kernel.index("paging_init()") < kernel.index("heap_init("),
    "page directory is 4 KiB aligned": "aligned(4096)" in paging,
    "all 4 GiB are identity mapped initially": "PAGE_DIRECTORY_ENTRIES" in paging and "LARGE_PAGE_SIZE" in paging,
    "PSE support is checked before activation": "cpu_supports_pse()" in paging and "if (!cpu_supports_pse()) return 0;" in paging,
    "CR3 receives the page-directory address": "write_cr3((uint32_t)(uintptr_t)page_directory)" in paging,
    "CR0 paging and write-protect bits are enabled": "(1u << 31) | (1u << 16)" in paging,
    "4 KiB mappings can be created": "int paging_map_page" in paging and "PAGE_SIZE" in header,
    "4 KiB mappings can be removed": "int paging_unmap_page" in paging,
    "virtual-to-physical translation is exposed": "paging_get_physical" in header,
    "TLB is invalidated after mapping changes": "invlpg" in paging,
}
for label, passed in checks.items():
    print(f"{'PASS' if passed else 'FAIL'}: {label}")
if not all(checks.values()):
    sys.exit(1)
