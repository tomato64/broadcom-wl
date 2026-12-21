# dhd/vendor/ — third-party material for dhd.ko

Provenance: FreshTomato `freshtomato-arm`, as of FT 2026.4 (commit a057c476ea).
Same rule as ../../vendor/: this repo must not gain a public remote.

| path | source | |
|---|---|---|
| `dhd/dhd.o` | `release/src-rt-6.x.4708/router/dhd/linux/2023/dhd.o` | the blob (the default "2023" driver FreshTomato builds the R8000 with) |
| `include/` | `release/src-rt-7.x.main/src/include/` | SDK7 headers, minus its Makefile/epivers generator |
| `common-include/` | `release/src-rt-7.x.main/src/common/include/` | |
| `shared/linux_osl.c` | `release/src-rt-7.x.main/src/shared/linux_osl.c` | the OSL dhd.o imports from FreshTomato's kernel; edits marked WL-SHADOW-PATCH |

The 2.6.36 ABI reference is FreshTomato's
`release/src-rt-7.x.main/src/linux/linux-2.6.36` (config_base + headers),
read in place by ../shadow/mkoffsets236.sh rather than vendored.
