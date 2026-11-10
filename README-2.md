# MemOS Part 2

Akash Sivanandan
BU ID: U90668461

## Virtual disk configuration

The verified uploaded disk image, `uploads/memOS_2.img`, is **36,642,816 bytes**.
Its geometry is **71 cylinders, 16 heads, and 63 sectors per track**, with
**512 bytes per sector**:

```text
71 × 16 × 63 × 512 = 36,642,816 bytes
```

The cylinder count uses the BUID suffix **61**: `10 + 61 = 71`.
The ext2 partition begins at sector 63, byte offset **32,256**.

## Implementation notes

The assembly entry point in `memos_2.s` disables interrupts, clears the direction
flag, sets up a 16 KiB stack, and passes the Multiboot magic and boot information
address to `kernel_main`.

`kernel.c` validates the boot information and the map, keeps pointers to its
nonempty records, and displays the result in VGA text mode.

## Building and running

On macOS, `make` uses the ELF cross assembler and linker, with cross GCC if
available or Clang targeting i386 ELF. Override `CROSS_COMPILE` to select another
ELF toolchain. Inside i386 Puppy Linux, use:

```sh
make -f makefile_vm clean
make -f makefile_vm
```

Replace the `kernel.elf` referenced by your GRUB installation and reboot to test
with GRUB. Alternatively, QEMU can load the current Multiboot ELF directly:

```sh
make run-kernel
make run-kernel MEMORY=512
```

`make run` boots the supplied static `memos-2.img` with 128 MB of RAM. It does not
build the kernel or update that image, so it does not show these source changes.
Both QEMU targets accept `MEMORY` and `QEMU` overrides; `make run` also accepts
`IMAGE`.

## Files

- `memos_2.s`: Multiboot header, stack and assembly entry point.
- `kernel.c`: Multiboot validation, map processing, buffered VGA display,
  keyboard polling and address graph.
- `linker.ld`: ELF layout, starting at physical address `0x00100000`.
- `Makefile`: Cross build, static-image boot and current-ELF boot targets.
- `makefile_vm`: Build using tools available inside i386 Puppy Linux.
- `memos-2.img`: Previously exported bootable disk image.

## Map validation and totals

The kernel checks the Multiboot magic, boot information address, map-present
flag, map length and map address bounds. Each record is traversed using its
reported size plus the four-byte size field, so extended records are supported.
Truncated records, undersized records, overflowing address ranges and overflowing
usable-memory totals produce an error screen and halt the CPU.

Up to 128 nonempty entries are indexed by pointers into GRUB's map. The map is
never modified. Zero-length entries are skipped because they have no inclusive
endpoint. A map exceeding that capacity or containing no usable memory also
produces an error screen.

Only Type 1 lengths contribute to total usable RAM. The total is displayed in
whole MiB, rounded down after summing. It includes RAM occupied by the kernel;
it does not measure memory available for allocation.

## Screen and navigation

The kernel composes an 80-column, 25-row screen in memory before copying its
2,000 cells to VGA memory at `0xB8000`. Every page contains the welcome message,
usable-memory total, type legend, address graph and up to 12 map entries.

Entries display their base, **inclusive** end (`base + length - 1`) and type.
Compact range labels allow two full 64-bit addresses to fit on one row.
The legend uses USABLE, RESERVED, ACPI RECLAIMABLE, ACPI NVS and BAD/OTHER;
Type 5 and unrecognized types share BAD/OTHER.

**N** or **Space** advances a page; **P** goes back. The page counter shows the
current and total pages. Navigation stays within the valid page range, and the
last page remains interactive. Keyboard input is read by polling PS/2 ports
`0x64` and `0x60`, translating make codes and ignoring releases and unrelated
input. Interrupts stay disabled.

## Address graph

The graph shows the physical address layout from zero through the last byte of
the highest usable RAM region, including any gaps. The smallest power-of-two
bytes-per-column scale that fits this range into 80 columns is displayed.
Regions above the RAM zone remain in the paginated list, and regions crossing
its end are clipped for graph rendering only.

Usable memory is green, reserved red, ACPI reclaimable blue, ACPI NVS magenta,
and bad/unknown white. When several types share a column, the displayed priority
is bad/other, reserved, ACPI NVS, ACPI reclaimable, then usable. Boundary columns
can therefore contain more than the displayed type. Blank columns mean
unreported addresses or space beyond the RAM zone.
