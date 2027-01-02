# NVMe Storage Integration (BH-STORAGE-P0-006B / 006C)

## Scope

This document describes the host-qualified integration of the existing NVMe
command/queue/namespace engine with the Bharat-OS block I/O abstraction, block
cache, GPT/MBR partition discovery, bounded volumes and read-only FAT32
filesystem. The simulator remains a host-test backend; host results are not
real-device qualification.

## Backend boundary and current status

`nvme_backend.h` defines a transport execution boundary for monotonic time,
DMA preparation/synchronization, device progress, reset and removal. The
adapter requires an explicit backend and uses the existing portable command
preparation and queue engine for either backend. The test-only
`nvme_sim_backend.c` adapts the simulator without placing simulator types or
simulator completion calls in the production block adapter. A timed-out
operation blocks further use of its DMA buffer until backend reset succeeds.

**BH-STORAGE-P0-006C is not qualified or complete.** This change does not add
PCI NVMe discovery, native MMIO/controller initialization, native admin or
I/O execution, or a QEMU NVMe runtime target. No actual QEMU NVMe device has
been read.

The existing DMA APIs expose `dma_buffer_map_device()`'s privileged
kernel-driver path and `dma_map_buffer(iommu_device_t *, ...)`, but the PCI
driver interface does not provide an authorized PCI-BDF-to-`iommu_device_t`
binding. The declared `dma_alloc_coherent()` entry point also has no
implementation. A native backend must resolve this device-scoped mapping
contract or explicitly fail closed when it cannot honor the active IOMMU
policy; it must not invent a device token or use a CPU pointer as a DMA
address. The QEMU runtime also needs a supported driver-start/test hook before
serial evidence can be produced.

## Reusable Adapter

`core/drivers/storage/nvme/nvme_block_device.h` and `.c` provide a minimal
NVMe-to-`bh_block_device_t` adapter (`nvme_block_adapter_ctx_t`). The adapter
binds an explicit backend, submission/completion queue and parsed geometry to
the authoritative block device structures. It exposes:

- `nvme_adapter_bh_read/write/flush` for partition/volume/FAT32 consumers.
- `bh_block_device_t` access via `nvme_block_adapter_bh_device`.
- `block_device_t` with driver ops via `nvme_block_adapter_block_device`.

Synchronous operations use `nvme_queue_submit` and `nvme_queue_poll`. Backend
progress and DMA synchronization are explicit callbacks; production code
cannot silently select simulator completion.

## Integrated Pipeline

FAT32 reader -> bounded volume -> partition discovery -> bh block device ->
NVMe command preparation -> submission/completion queues -> simulated NVMe
backend.

This is the host-qualified path only. Native PCI/MMIO/DMA execution is not yet
connected.

Verified by `quality/tests/host/drivers/test_nvme_storage_integration.c`:
superfloppy, MBR and GPT images; root/nested enumeration and file reads;
fault injection; 20,000 lifecycle reads.

## Performance (host software, simulated backend)

- 20,000 sequential single-block reads: 0.36 s (~55,000 software IOPS).
- Adapter object size: 7,672 bytes (text 7,536).
- No floating point dependency; caller-owned buffers.

## Fault Injection

Backend read/write failure, failed flush, command timeout, queue exhaustion,
invalid completion, device removal/replacement and corrupted partition/FAT
metadata propagate to the original consumer. A timed-out command retains its
queue/DMA ownership and prevents another adapter operation until a successful
reset. A failed operation never returns successful data.

## Freestanding and dependency safety

- Production adapter string/memory header: `core/kernel/include/lib/base/string.h`.
- Authoritative provider: kernel base string implementation, linked by the
  kernel target; the adapter target uses its private kernel include path and
  kernel build options.
- Strict GCC and CMake/CTest host integration: PASS.
- ASan/UBSan host integration: PASS.
- GCC `-ffreestanding -fno-builtin -nostdlib` compilation of the adapter and
  backend: PASS. `nm -u` reports expected references to the kernel
  `memcpy`/`memset` and other NVMe objects; a final freestanding kernel link is
  NOT_RUN.
- Architecture builds of a native NVMe path and duplicate-symbol audit across
  the final kernel image: NOT_RUN (native path is not implemented).
- QEMU NVMe runtime and actual data-read evidence: NOT_RUN.
- Canonical five-target QEMU boot matrix: PASS for the existing kernel targets;
  it does not exercise NVMe.
- QEMU x86_64 NVMe device model availability: PASS (`qemu-system-x86_64
  -device nvme,help`); no Bharat-OS guest read was performed.
- The x86_64 QEMU debug build with `BHARAT_STORAGE_DRIVERS=nvme`: PASS for the
  configured build. This does not qualify a native controller backend or prove
  its objects are linked into an executing device path.

## Verification Commands

Direct GCC (strict):

```
gcc -std=c11 -D_FILE_OFFSET_BITS=64 -D_POSIX_C_SOURCE=200809L \\
  -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow \\
  -I interface/include -I core/stacks/include -I core/kernel/include \\
  -I core/drivers/storage/nvme \\
  quality/tests/host/drivers/test_nvme_storage_integration.c \\
  core/drivers/storage/nvme/nvme_protocol.c \\
  core/drivers/storage/nvme/nvme_namespace.c \\
  core/drivers/storage/nvme/nvme_queue.c \\
  core/drivers/storage/nvme/nvme_block.c \\
  core/drivers/storage/nvme/nvme_backend.c \\
  core/drivers/storage/nvme/nvme_sim_backend.c \\
  core/drivers/storage/nvme/nvme_sim.c \\
  core/drivers/storage/nvme/nvme_block_device.c \\
  core/stacks/storage/partition/partition.c \\
  core/stacks/storage/volume/volume.c \\
  core/stacks/storage/fs/fat32/fat32.c \\
  -o test_nvme_storage_integration
```

ASan/UBSan:

```
... -fsanitize=address,undefined -g ...
```
