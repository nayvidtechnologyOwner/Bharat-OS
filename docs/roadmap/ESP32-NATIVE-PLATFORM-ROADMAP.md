---
title: Bharat-OS ESP32 Native Platform Support — BH-ESP-WP-001
status: Proposed
owner: Platform, Architecture and SDK Working Groups (proposed)
last_updated: 2027-01-02
tags: [roadmap, esp32, xtensa, esp32s3, riscv32, embedded, iot, robotics, native, sdk, qemu]
see_also:
  - HARDWARE-BOARD-ROADMAP.md
  - SDK-PRODUCTION-ROADMAP.md
  - SDK-PRODUCTION-EXECUTION-PLAN.md
  - EDGE32-PRODUCTION-ROADMAP.md
  - ../architecture/embedded-board-support-framework.md
  - ../dev/target-yaml-authoring-guide.md
  - ../boards/esp32/README.md
---

# BH-ESP-WP-001 — ESP32 native platform support

**Status: PROPOSED / source review only.** This roadmap is an architecture and work-package proposal, not a working port. No new target, toolchain, ABI, driver, maturity entry, production badge or hardware result is introduced by this documentation PR.

## 1. Product decision and first reference board

Bring Bharat-OS natively to the Espressif MCU ecosystem, enabling a compact, headless, low-footprint operating system for civilian IoT nodes, data loggers, industrial sensing, educational robots and companion-controller diagnostics. Use **ESP32-S3R8 with 8 MiB octal PSRAM and a board/module with 8 MiB quad SPI flash** as the first resource-rich reference. The preferred concrete board is **ESP32-S3-DevKitC-1-N8R8 / ESP32-S3-WROOM-1-N8R8**, pending physical identification and availability. ESP32-S3R8 is the SoC/PSRAM variant; the flash capacity belongs to the module/board configuration, not a guarantee for every S3R8 device.

[![Espressif ESP32-S3-DevKitC-1 official annotated board reference](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/_images/ESP32-S3-DevKitC-1_v2-annotated-photo.png)](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html)

*Reference image: Espressif's official DevKitC-1 guide. This is a family/reference photograph; the pictured module's ordering suffix is not proof of N8R8. Verify the actual module marking, board revision and flash/PSRAM detection. Images are linked from the original publisher, not copied into the repository or relicensed.*

First report: actual SoC revision, board/module marking, boot ROM, flash ID/capacity/mode, verified PSRAM type/capacity, usable SRAM, physical debug path, silicon errata, board-reserved pins, available peripheral clocks and current security configuration. A generic ESP32-S3 development board with 16 MiB flash or no PSRAM is a **different target tuple**. See the [illustrated reference-board guide](../boards/esp32/README.md).

### Non-goals and invariants

- No application running inside ESP-IDF/FreeRTOS is called a native Bharat-OS port. Reuse a reviewed, licensed vendor bootloader, ROM interface or isolated low-level hardware component where necessary; own the application entry, interrupt vectors, scheduler, time, memory and native runtime. If an adapter requires FreeRTOS, report it as a hosted/companion experiment, never native.
- One common Bharat-OS kernel, no fork of the scheduler or capability model. New architecture-specific code belongs under the appropriate arch layer. Chip/board policy stays in platform/board configuration; driver hardware control in drivers; resource allocation and policy in existing services.
- First stage is one active CPU, trusted static/direct runtime, no arbitrary untrusted applications, no Linux/Android/Windows personalities, no GUI, no wireless and no SMP promise. A later protected profile requires affirmative hardware enforcement proof and an accepted design. Do not call SPI flash/PSRAM cache address translation a Full MMU or MMU-Lite process isolation mechanism.
- Protect current shared code and existing RISC-V, CPU/thread, kernel, GUI and active board work; planning-only now. No production configuration or existing validation requirement is relaxed. See [AGENTS.md](../../AGENTS.md).

![Proposed ESP32-native layering and progression](../assets/architecture/esp32-native-platform.svg)

## 2. Current repository evidence and gaps

Source baseline: [developer 2523d28](https://github.com/CloudCarpentry/Bharat-OS/commit/2523d28f970019c96efc50ef36f32ea7d23f56dd), after SDK execution PR [#1566](https://github.com/CloudCarpentry/Bharat-OS/pull/1566). Review of repository tree and selected source files, not a runtime or build audit. Open PR snapshot at this review included #1565 (PWM ownership), #1567 (SMBIOS), #1568 (USB audio); agent work not visible as a PR must also be coordinated before code assignments.

| Source evidence | Implication / gap |
|---|---|
| [Xtensa32 README and scaffold](../../core/arch/xtensa/xtensa32/README.md); [boot stub](../../core/arch/xtensa/xtensa32/boot_stub.S), [context skeleton](../../core/arch/xtensa/xtensa32/context_switch.c), [interrupt stub](../../core/arch/xtensa/xtensa32/interrupt_entry.S), [user entry](../../core/arch/xtensa/xtensa32/user_entry.c) | Boot/IRQ return-only placeholders, context switch no-op and user entry unsupported. They are not evidence of actual Xtensa execution or isolation. Reuse this location, do not create a parallel Xtensa kernel. |
| [Architecture CMake](../../core/arch/CMakeLists.txt), [root CMake](../../CMakeLists.txt), [build validator](../../tools/build/validators.py) | Target validation recognizes 'xtensa' / 'XTENSA', but arch implementation selection and root architecture name/capability support require implementation and approval. No Xtensa target in [arch maturity](../../delivery/targets/arch_maturity.yaml); no new maturity claims. |
| [RV32 implementation](../../core/arch/riscv/riscv32/), [maturity inventory](../../interface/contracts/implementation_maturity.json) | Existing RV32, PMP, M-mode and runtime concepts can be reused after owner review; ESP32 interrupt matrix/timer/cache/ROM boot and ISA are not QEMU virt/PLIC/CLINT or THEJAS. Do not modify shared RV32 code or map ESP32 onto ARIES. |
| [Board schema](../../tools/schemas/board.schema.yaml), [target schema](../../tools/schemas/target.schema.yaml), [board linker generator](../../tools/board/linker_generator.py), [ISA checker](../../tools/board/isa_validator.py) | Board architecture enum is ARM/RV32 only; template selection has no Xtensa path; existing ISA checker is RISC-V-specific. ESP flash/PSRAM alias accounting and image format/loader/flash adapter must be designed. Do not bypass schema by declaring Xtensa as ARM/RV32 or pass a raw flat binary as an ESP image. |
| [Existing ARIES native profile](../../delivery/targets/boards/riscv32_aries_v3_native_128k.yaml), [embedded framework](../architecture/embedded-board-support-framework.md), [board tests](../../quality/tests/board/) | Reuse the compact profile pattern, generator, reserved-memory, MMIO collision and test discipline, not ARIES addresses, ISA flags, boot or protection declarations. |
| [Existing toolchain catalogue](../../delivery/cmake/toolchains/), [SDK](../../interface/sdk/README.md), [SDK tooling](../../tools/sdk/), [SDK execution plan](SDK-PRODUCTION-EXECUTION-PLAN.md) | No Xtensa toolchain file in inspected catalogue. Add candidate rows/pack through BH-SDK-PROD-001/002/003/004/009 after agreement. No copying host libc or broadening SDK support table from headers alone. |
| [Freestanding dependency gate](../reviews/BH-BUILD-P0-009-freestanding-dependency-gate.md) | Reuse native artifact auditor, runtime ownership checker and compile/link fixtures; extend with owner-reviewed Xtensa and ESP RV32 target fixtures, not a second checker. |
| [Robotics roadmap](industries/robotics.md), [sensor acquisition](../dev/native-sensor-acquisition-streaming.md), [ADR 018](../adr/018-virtual-robotics-device-path.md) | Use existing native device/service interfaces and real capability lifecycle on qualified protected targets. Trusted direct fallback may not claim enforcement; repeat sensor/actuator tests on hardware. |

No ESP-specific board directory or board target was present in inspected platform/boards and delivery/targets/boards; no ESP-specific QEMU target is authorized by this document. Repository status can change; rerun the task router, read relevant AGENTS files, and check open PRs before implementation.

## 3. ESP32 family sequencing

All rows are proposed candidates, not qualified hardware. Source specifications identify silicon features, not Bharat-OS support. Pin exact module/board, chip revision, ISA/compiler configuration, bootloader and image layout before a task begins. C-series/H-series/P-series support is **not** a blanket extension of the S3 port.

| Priority | Chip family / ISA | Characteristics and candidate use | First proof and exclusions |
|---|---|---|---|
| P0 | ESP32-S3 / Xtensa LX7, dual high-performance cores | Up to 240 MHz, nominal 512 KiB on-chip SRAM, 8 MiB PSRAM variant selected, separate 8 MiB flash; Wi-Fi 2.4 GHz / BLE, USB, programmable peripherals | one CPU, native ROM→bootloader→Bharat entry, UART, timer, actual PSRAM test; CPU1 held offline until explicit SMP gate |
| P1 | Original ESP32 / Xtensa LX6, single/dual depending part | nominal 520 KiB SRAM, Wi-Fi and BT classic/BLE; module-specific flash and PSRAM | DevKitC V4/WROOM-32E (or independently identified WROVER for PSRAM) with own memory/clock/interrupt/ROM map and ABI; validate different exception/vector configuration |
| P1 | ESP32-S2 / Xtensa LX7, single-core | nominal 320 KiB SRAM, Wi-Fi, USB; no Bluetooth | smaller no-PSRAM native profile, own SoC HAL and budget, no assume S3 features |
| P1 **RV track** | ESP32-C3 / RV32 RISC-V, single-core | nominal 400 KiB SRAM; vendor documents RV32IMC, PMP, Wi-Fi/BLE | only after RV32 owners agree; separately prove ESP interrupt matrix, M-mode, time/interrupt, PMP if actually used; no PSRAM assumption |
| P2 | ESP32-C2 / ESP8684 RISC-V | smaller Wi-Fi/BLE target | separate minimal footprint and silicon availability audit; no C3 linker reuse without proof |
| P2 | ESP32-C6 / RISC-V HP + LP | Wi-Fi 6, BLE and 802.15.4 | first HP core only; LP core/Thread/Zigbee features separately gated |
| P2 | ESP32-H2 / RISC-V | BLE / 802.15.4, no integrated Wi-Fi | separate sensor/mesh pack after native peripheral and radio support; do not advertise Wi-Fi |
| P3 | ESP32-C5 and ESP32-C61 / RISC-V | newer connectivity parts; board-specific PSRAM options | review actual toolchain, board and silicon specification before opening implementation tickets |
| P3 | ESP32-P4 / RISC-V high-performance dual HP + LP | higher-compute/HMI/camera/companion-class candidate; no integrated radio | separate SMP/cache/peripheral port and later GUI coordination; external radio companion requires independent interface qualification |
| Discovery | other/new Espressif chips, modules, boards | maintain candidate register including exact supported ISA and toolchain | no automatic family-wide support claim, no ISA aliases |

Vendor baseline: [chip series comparison](https://docs.espressif.com/projects/esp-idf/en/v5.0.8/esp32s2/hw-reference/chip-series-comparison.html), [ESP-Techpedia board selection](https://docs.espressif.com/projects/esp-techpedia/en/latest/esp-friends/get-started/board-selection.html), [ESP32 family memory map](https://developer.espressif.com/blog/2024/08/esp32-memory-map-101/). Review current chip-specific datasheets/TRMs, not just summaries.

## 4. Boot, memory and native kernel architecture

### 4.1 Boot chain, image and ownership

Preferred initial boot: ROM supported by Espressif → reviewed second-stage bootloader (source/license/version pinned; does not start FreeRTOS) → valid Espressif application-format image containing the native Bharat-OS entry. Keep reset/clock/cache/PSRAM initialization as explicit handoff requirements. Prove whether vendor bootloader leaves sufficient state mapped or whether Bharat startup must initialize it; never assume an IDF application entry function or scheduler runs first.

- Resolve chip-specific ROM boot/flash format, load segments, MMU cache mapping, vector base/alignment, entry PC, stack, reset reason and CPU1 reset/park state. Validate linked entry and image with the selected Espressif tooling; ROM loaders expect ESP images, not generic ELF or objcopy raw binaries.
- Native entry must initialize DRAM data/BSS with correct load/virtual addresses, establish an IRAM-safe early stack and panic UART, initialize architecture-specific exception/interrupt vectors and monotonic clock before enabling interrupts, publish discovered memory to approved HAL, and enter the existing kernel via a reviewed port-specific handoff. Avoid direct interrupts before the vector base and stack are valid.
- Choose Xtensa compiler call ABI (windowed versus call0) with actual vendor toolchain/linker and ROM entry contract. Do not mix incompatible object or context-frame ABIs. Define assembly/C frame layout, register ownership, special registers, window overflow/underflow, interrupt level nesting, lazy/explicit coprocessor state, stack alignment and context-switch behavior. A port-local test must demonstrate registers and stack preserved across yield, timer preemption, fault and context restore; no fake return or no-op.
- Core-local ownership and bounded wait rules remain; initial UP build does not implement/require remote scheduling or IPI. Later core2 bring-up needs an accepted SMP plan, boot synchronization, interrupt routing, atomics/cache sharing, visibility, context/state tests, and evidence of the actual two online S3 cores; do not modify existing SMP gates or pretend it has four cores.
- LVL/PS, interrupt matrix routing/priority, system timer / timer groups, watchdog and exception entry differ by chip. Write architecture-specific low-level mechanism under core/arch; SoC/board clock, pinmux and routing metadata under platform; drivers behind HAL/device contracts. No invented constant addresses; use TRM and board manifest.
- ESP RV32: audit vendor ISA attributes and CSR/privilege behavior, linker origin, trap/interrupt vector table, interrupt controller, memory ranges, cache, machine timer, PMP region encoding and startup. No assumption of SBI/Sv32, generic PLIC/CLINT or RV32GC; C3 vendor spec is RV32IMC. If existing common code assumes A extension/atomics or a QEMU board register, raise a separate RV32 owner task; never silently use unsupported instructions or change common RV32 behavior.

### 4.2 Protection stages and native ABI

| Stage | Supported claim if tests pass | Explicitly excluded until later |
|---|---|---|
| Trust T0 | native CPU boot, one trusted statically linked program/diagnostics, direct runtime; no private untrusted memory domains | no user syscall or capability isolation claim; no fake user entry, no raw handles manufactured |
| T1 | trusted bounded scheduler/timer, native SDK for exact direct-profile API subset, internal memory and driver lifecycle | no untrusted multi-app processes, no cross-core sharing, no general heap-after-init guarantee without proof |
| T2 | protected profile only after reviewed PMS/world-controller or PMP design with real user/privileged entry, regions, revoke, usercopy and negative faults on specific chip | no MMU_FULL or demand paging; no designation as MPU_ONLY/PMP_ONLY before actual mechanism validation |
| T3 | dual-core native only after port-specific SMP/ownership/interrupt/context and fault tests; optional qualified services | no general app compatibility, no hard RT or safety certification |

Flash/PSRAM mapping controls cache-visible instruction/data ranges. It is not a process page-table API and does not imply per-app isolation. Evaluate ESP32-S3 PMS, CPU exception semantics, world controller and actual expressiveness against the Bharat protection contract; T2 may remain blocked/unsupported. RV32 PMP permission and region count must be verified on the exact silicon, with M/U entry and negative accesses. The existing no-protection direct profile must be reviewed for Xtensa integration and needs a visibly trusted-only label. If no hardware proof, maintain NONE or fail closed; no fallback labelled protected.

Native public UAPI remains authoritative; no new syscall IDs or firmware-specific ABI without ADR, contract registry and review. When a native SDK API cannot be implemented in direct mode, return the appropriate documented unsupported error; software bookkeeping cannot substitute for hardware authority. Protected usercopy/fault recovery and any call-ABI change require dedicated security/arch review.

![ESP32-S3 memory and boot architecture](../assets/architecture/esp32-native-memory-boot.svg)

### 4.3 S3R8 memory budgets — proposed, not measured

Use binary units (KiB = 1024 bytes, MiB = 1024 KiB); check vendor-labelled capacities and detected size. Nominal 512 KiB SRAM is **not** the same as allocatable DRAM plus IRAM; portions are reserved/cache-dependent and address windows can alias. RTC SRAM is separate, not general heap. Board linker needs physical-backing IDs/capacity accounting so mapped I/D aliases cannot be summed twice. Only measured usable internal memory is admitted. PSRAM is cache-backed, not deterministic SRAM; keep vectors, critical handlers, stacks, panic logging, flash/cache-off path, DMA descriptors and initial allocator metadata internal. The vendor documents PSRAM inaccessibility when flash cache is disabled and restricted external DMA. Start with all DMA buffers internal; optional PSRAM DMA only after capability, cache, alignment and real hardware checks.

| Resource | Nominal/module capacity | Bring-up target |
|---|---:|---|
| On-chip internal SRAM | 512 KiB (physical, includes unavailable portions) | start with **256 KiB** combined IRAM/DRAM *budget* after reservations; can only proceed if actual usable placement fits |
| External PSRAM | 8 MiB octal (R8) | optional data pool; bring-up must work with PSRAM disabled; validate size, mapping and failure behavior before enabling |
| SPI flash | 8 MiB quad (N8R8 module) | one native image first; later signed A/B and data allocations |
| RTC/retention memory | board/SoC-specific | off by default; dedicated later retention/sleep evidence |

Proposed 256 KiB internal capacity roll-up. These are ceilings/reservations for engineering, not measured usage, and each byte is accounted only once (separate IRAM and DRAM placement checks required).

| Internal pool | Budget KiB | Reason |
|---|---:|---|
| IRAM critical instructions/vectors | 48 | cache-off closure, interrupts, early code |
| DRAM static kernel/native state | 48 | data/BSS, allocator metadata, device state |
| boot/kernel/IRQ/fault stacks | 24 | dedicated stack and guards; includes one CPU |
| trusted program/thread stacks | 24 | bounded count and high-water measurement |
| internal heap/pools | 48 | deterministic allocation policy where applicable |
| DMA buffers/descriptors | 24 | internal, aligned and bounded, no overlap with heap |
| diagnostics/panic state | 8 | independent of PSRAM/cache |
| mandatory unallocated margin | 32 | unexpected ROM/cache/driver overhead and growth |
| **Total** | **256** | hard proposed ceiling / actual availability gate |

If linked or observed IRAM/DRAM capacity is below requirement, profile must shrink or report BLOCKED. No budget increase to conceal regression. Measure actual static sections, alias-safe reservations, stack high-water, peak heap, fragmentation, DMA allocations and free internal margin. Reuse [footprint guide](../dev/footprint-enforcement.md). Initial ESP32-LX6, S2 and C-series budgets require distinct measured baseline; never use S3 PSRAM requirement for them. Start with 128–256 KiB internal target **candidates**, only after memory inventory; no promised universal bound.

PSRAM pool example (max selectable): 2 MiB noncritical application buffers, 2 MiB telemetry/sensor replay, 1 MiB opportunistic cache/storage staging, 1 MiB optional data workload, 2 MiB unallocated/guard. Sum 8 MiB; actual usable capacity can be less because mapping/metadata/alignment. Release test must include absent/faulted PSRAM, cache-off flash update, allocator quota/overflow, buffer lifetime, end-to-end data verification and no internal critical path relying on external buffers. Do not use PSRAM as unbounded PMM/RT heap or account aliases as separate capacity. PSRAM is volatile; persistence goes through flash service.

Proposed 8 MiB flash allocation for **later** signed/update-capable variant. Relative partition budgets are conceptual, not a flash command, partition CSV or production address map. Exact chip-specific bootloader/partition table/OTA metadata, signed image overhead and alignment must be derived and checked by reviewed packager (64 KiB prefix may need revision). First bring-up uses only approved one-image layout; recovery/OTA added only after owner/security review.

| Flash allocation | Budget KiB | Condition |
|---|---:|---|
| bootloader/partition/metadata prefix | 64 | fit actual S3 bootloader + metadata; no overwrite or assumed offsets |
| native app slot A | 2048 | complete ESP app image and signature fit |
| native app slot B | 2048 | optional OTA staging; coexistence and rollback |
| recovery/scratch candidate | 1024 | no field recovery claim until tested |
| data/log partitions | 2048 | bounded storage/wear/power-loss tests |
| unallocated reserve | 960 | preserve sizing margin |
| **Total** | **8192** | 8 MiB; generated layout no overlap/out-of-device writes |

Use vendor [startup flow](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/startup.html), [partition table](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/partition-tables.html), [image format](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/system/bootloader_image_format.html), [external RAM restrictions](https://docs.espressif.com/projects/esp-idf/en/release-v6.0/esp32s3/api-guides/external-ram.html), [memory map](https://developer.espressif.com/blog/2024/08/esp32-memory-map-101/). No physical flash/fuse operation is implied by this plan.

## 5. Board manifest, target YAML and build plan

Use the current [target authoring guide](../dev/target-yaml-authoring-guide.md), [target schema](../../tools/schemas/target.schema.yaml), [board schema](../../tools/schemas/board.schema.yaml), [target resolver](../../tools/build/target_resolver.py), and [board framework](../architecture/embedded-board-support-framework.md). No YAML is added to delivery/targets because the contracts and native backend are not implemented. The examples below are **design fixtures in Markdown only**: new enum/transform/backend/preset names are proposals, intentionally not valid runnable targets now. A later code PR must add validation, package/flash/run guards, negative fixture tests and new paths with owner approval. Schema validation alone would not enable a target.

### 5.1 Target identities

| Suggested future target YAML (not present) | Arch, board identity | Purpose / dependencies |
|---|---|---|
| delivery/targets/boards/xtensa_esp32s3_n8r8_native_boot.yaml | xtensa, esp32s3_devkitc1_n8r8 | trusted native headless one-core, SRAM only initial; BSP/boot/arch |
| delivery/targets/qemu/xtensa_esp32s3_native_headless.yaml | xtensa, esp32s3_qemu (separate manifest) | vendor fork machine/flash image; not physical qualification |
| delivery/targets/boards/xtensa_esp32s3_n8r8_native_iot.yaml | xtensa, same verified physical board | optional PSRAM, GPIO/UART/sensor/storage after boot; wireless separately gated |
| delivery/targets/boards/xtensa_esp32s3_n8r8_native_robotics.yaml | xtensa, same verified board | bounded sensor/diagnostics pack; safe physical fixture only |
| delivery/targets/qemu/xtensa_esp32_native_headless.yaml | xtensa LX6, esp32_qemu | LX6 separate compiler/board config and model |
| delivery/targets/boards/xtensa_esp32_devkitc_native_boot.yaml | xtensa LX6, actual module-specific board | no assumed PSRAM |
| delivery/targets/boards/xtensa_esp32s2_native_boot.yaml | xtensa LX7 S2 selected hardware | physical only until matching simulator verified |
| delivery/targets/qemu/riscv32_esp32c3_native_headless.yaml | riscv32, esp32c3_qemu | independent vendor fork, owner-gated |
| delivery/targets/boards/riscv32_esp32c3_native_boot.yaml | riscv32, actual C3 board | separate M-mode SoC adapter; RV32 owner gate |

Further C2/C6/H2/C5/C61/P4 target names wait for exact board IDs. Use existing architecture naming normalization consistently: validator currently maps arch: xtensa → BHARAT_ARCH_FAMILY: XTENSA, but root CMake and arch selection need reviewed integration; do not introduce an alternative alias for one file only.

### 5.2 Board manifest design (illustrative only)

Future path platform/boards/esp32s3_devkitc1_n8r8/board.yaml. The placeholders are deliberate; do not insert into active manifests or run a linker using them. Validate addresses and physical-backing aliases from datasheet, TRM, ROM reservation and hardware discovery. Board schema needs proposed Xtensa architecture enum, optional physical backing/alias and cache policy, image layout and PSRAM description; do not misuse current flash region to represent an unrelated MMIO window.

```yaml
board: esp32s3_devkitc1_n8r8
soc: esp32s3r8
architecture: xtensa-lx7          # NEW proposed board architecture enum
cpu: lx7
clock_hz: 240000000               # maximum candidate; runtime actual measured
memory:
  iram:
    origin: "<verified-iram-window>"
    length: "<verified-usable-length>"
    executable: true
    writable: true
    type: sram
  dram:
    origin: "<verified-dram-window>"
    length: "<verified-usable-length>"
    executable: false
    writable: true
    type: sram
  psram:
    origin: "<verified-mapped-window>"  # proposed optional/cache-backed region
    length: 8M
    executable: false
    writable: true
    type: psram
storage:
  spi_flash:
    type: spi_nor
    capacity: 8M
    memory_mapped: true           # via verified cache/flash mapping
    xip: true
runtime:
  kernel_stack: 8K                # illustrative subset of total stack budget
  application_stack: 4K           # per trusted sample, not total stack budget
  heap: 48K
  mode: minimal
protection:
  model: NONE                     # trusted bring-up only; NOT isolated userland
boot:
  entry: _start                    # confirm port's actual entry symbol
  vector_location: iram
  protocol: esp_rom_flash          # NEW proposed contract
  execution_model: flash_xip      # split IRAM/DRAM/XIP; generator must support it
devices:
  console: uart0
  timer: esp32s3_systimer          # candidate after timer/clock probe
  interrupt_controller: esp32s3_interrupt_matrix
# Required before enabling: verified MMIO/physical backing/alias/reserved
# regions, vectors/alignment, pin ownership, flash/PSRAM mode, board revision.
```

No actual base addresses in example. Reject placeholders, physical/alias overlap, out-of-bounds, missing boot/protection facts, unsupported chip variant, flash mode/voltage mismatch, duplicate GPIO ownership and unverified image/loader. Linker generated from a reviewed future Xtensa template (e.g. delivery/linker/templates/xtensa_esp_mcu.ld.in) plus board manifest, not hand-edited duplicate linker. Require segment address/permission/alignment, IRAM/DRAM physical bounds and cache-off call-graph closure; explicit application/interrupt stacks and heap; link failures for overflow and unresolved helpers. For ESP32-C3, use a reviewed ESP-specific RV32 linker/boot template extension only after RV32 owner approval; do not replace existing RV32 templates.

### 5.3 Physical target design fixture

```yaml
name: xtensa_esp32s3_n8r8_native_boot
kind: board_target
arch: xtensa
board: esp32s3_devkitc1_n8r8
device_profile: rtos
personality_profile: native
execution_profile: rt
gui_level: none
implementation_maturity:
  profile: DEVELOPMENT
userspace:
  runtime_model: direct
build:
  cmake_preset: xtensa-esp32s3-native-debug # NEW, not implemented
  cmake_defs:
    BHARAT_ARCH_FAMILY: XTENSA
    BHARAT_ARCH_BITS: 32
    BHARAT_TARGET_BOARD: esp32s3_devkitc1_n8r8
    BHARAT_DEVICE_PROFILE: RTOS
    BHARAT_PERSONALITY_PROFILE: NATIVE
    BHARAT_MAX_CORES: 1
    BHARAT_PROFILE_NONE: 'ON'
    BHARAT_PROFILE_MMU_FULL: 'OFF'
    BHARAT_PROFILE_MMU_LITE: 'OFF'
    BHARAT_PROFILE_MPU_ONLY: 'OFF'
    BHARAT_ENABLE_MMU: 'OFF'
    BHARAT_ENABLE_MPU: 'OFF'
    BHARAT_BOOT_GUI: 'OFF'
kernel:
  canonical_artifacts:
    elf: kernel/kernel.elf
    map: kernel/kernel.map
boot:
  protocol: esp_rom_flash            # NEW proposed schema enum
  artifact_format: esp_app_image     # NEW proposed format, NOT raw_bin
package:
  transforms:
    - type: esp_elf_to_app_image      # NEW adapter to pinned esptool
      input: kernel/kernel.elf
      output: esp/native_app.bin
    - type: esp_pack_flash            # NEW verified bootloader/partition/layout
      input: esp/native_app.bin
      output: esp/flash_plan.json
      options:
        board: esp32s3_devkitc1_n8r8  # resolve board-derived offsets, never hardcode
flash:
  backend: esptool                   # NEW adapter; resolve explicit host port
  artifact: esp/flash_plan.json      # hashes, chip, offsets, length, mode, policy
  verify: true
  reset_after_flash: true
debug:
  backend: gdb_remote
  symbols: kernel/kernel.elf
services:
  namesvc:
    state: disabled
  process_manager:
    state: disabled
  boot_displayd:
    state: disabled
```

No generic STUB allowlist, no test-only fake hardware success. Runtime direct profile and preliminary compiler flags must be reconciled with current preset/switch normalization. First image link may fail because common architecture/backend requires unsupported VM or runtime; raise owner blocker rather than introducing dummy operations.

### 5.4 QEMU design fixture (delta to physical target; not a runnable YAML)

```yaml
name: xtensa_esp32s3_native_headless
kind: qemu_target
arch: xtensa
board: esp32s3_qemu                 # separate simulated board capability record
# inherit concept only: native / RT / direct / DEVELOPMENT, single active CPU
# retain canonical ELF for symbols; create a full flash *simulation* image
boot:
  protocol: esp_rom_flash
  artifact_format: esp_app_image
package:
  transforms:
    - type: esp_elf_to_app_image
      input: kernel/kernel.elf
      output: esp/native_app.bin
    - type: esp_pack_qemu_flash
      input: esp/native_app.bin
      output: esp/qemu_flash.bin     # exact board-configured full flash size
run:
  backend: esp_qemu                  # proposed explicit vendor fork backend
  machine: esp32s3                   # candidate; require actual -machine help
  smp: 1                             # effective one active CPU required
  required_online_cpus: 1
  nographic: true
  serial: [stdio]
  boot_artifact: esp/qemu_flash.bin
debug:
  backend: gdb_remote
  symbols: kernel/kernel.elf
```

The delta omits required top-level fields intentionally; merge concept with explicit actual target design, not runtime YAML inheritance. Emulator may model a fixed two-core SoC: verify CPU1 remains parked/offline and native runtime reports one active CPU rather than forcing an invalid emulator option. Native app ELF stays canonical for ELF audit/debug. Do not use -kernel blindly; vendor flash image path requires correct machine-specific flash drive arguments and approved bootloader/partition table, derived from the pinned fork docs/probe. Never silently substitute QEMU virt, generic Xtensa or ordinary upstream QEMU. Init path must be identical enough that QEMU test is credible; compare hardware separately.

Proposed Nirmaan experience after implementation only: target list, resolve/dry-run, build, package, QEMU run, debugger and explicitly authorized physical flash. Existing commands must not be advertised as supporting these targets until implemented. Future CLI resolves board/profile/compiler/loader/capabilities and reports exact plan or BLOCKED. Flash requires operator-confirmed chip and serial probe, validated artifact/image segments, range/order/digest, explicit port, and no erase-all/eFuse/secure-boot mutation. Renderer/generator never guesses port, offsets or image layout.

## 6. SDK and toolchain strategy

Integrate the ESP pack with the existing [SDK Production Roadmap](SDK-PRODUCTION-ROADMAP.md) and [execution plan](SDK-PRODUCTION-EXECUTION-PLAN.md), not a second SDK/runtime. New compiler catalogue candidates:

| Target | Preferred compiler and debug tools | Qualification |
|---|---|---|
| ESP32-S3 / S2 / LX6 | Espressif Xtensa GCC/binutils (vendor unified xtensa-esp-elf tool set or chip-specific wrapper as appropriate to pinned release), matching Xtensa GDB/OpenOCD | compile for actual chip config and call ABI; ELF32 EM_XTENSA, correct entry, section/relocation/runtime helper closure, disassembly and object attributes where available; cross-link and run |
| ESP32-C3 etc. | Espressif riscv32-esp-elf GCC/binutils/GDB (exact selected vendor release; probe ISA/mabi, C3 RV32IMC baseline) | no accidental A/F/V extensions, M-mode vs S-mode instructions, stack/CSR compatibility, PMP and ELF attributes; do not alter current RV32 SDK defaults |
| LLVM/Clang | separate feasibility for Xtensa actual target/backend; RV32 LLVM with explicit tested flags | GCC first; compiler probe, actual target object/link/guest, no blanket LLVM support; no unsupported default |
| Hosts | Windows native PowerShell, WSL2 Linux, Linux x86_64; optional ARM64/macOS when tool availability proven | isolated binaries/cache, version/hash lock, spaces and Unicode paths, manifest/doctor checks, no PATH host contamination |

Proposed source integration: toolchain files under delivery/cmake/toolchains (e.g. xtensa-esp32s3-elf-gcc.cmake), matching CMake preset, current tools/sdk/build_sysroot.py and check_sdk.py, interface/sdk installed package and examples, authoritative core/lib runtime and board-specific link contract. Each future path is a proposal; use task router and resolve name collisions. ESP toolchain catalogue entry includes host tuple, chip config, target ISA/ABI, compiler/linker digest, OS ABI, memory/protection profile, board/flash/PSRAM, boot format, optional peripheral pack, versioned sysroot. Separate LX6/LX7/S2/S3/RV32 variants; no object mixing. RISC-V managed/language or Linux sysroots are out of scope for these MCUs.

Native C first: freestanding startup/CRT, approved compiler runtime helper closure, approved BharatLibC/functions and versioned SDK C ABI. No host libc, ambient IDF FreeRTOS/pthread/newlib assumptions or duplicated string/memory implementations. Host SDK may retain hosted tests with explicit backend. Isolate every licensed vendor low-level component with provenance, symbols, source/rebuild/license obligations, and prove it does not call another scheduler. Wireless components may have opaque firmware dependencies; stop and record if native integration or legal distribution cannot be proven; use an external qualified companion as a separately documented profile rather than pretending the native radio works.

C++ subset (static init, constructors/destructors, bounded allocation and explicit no-exceptions/no-RTTI where compatible) only after C gate. MicroPython feasibility for noncritical scripts only after runtime/memory and FFI evidence; not JVM/.NET, full ROS2, desktop Linux or Android. External installed C program builds outside repo and executes with observed marker/exit/controlled completion under native direct contract; protected deployment only after T2. **No separate copy of kernel or libc in each board pack**.

SDK release artifacts: relocatable installed headers and selected libraries, board/loader metadata and linker inputs, compiler release checksums, ELF/map, approved flash plan + artifacts, debug symbols, example/template, known limitations, test evidence, SBOM/license/provenance, signature/verification and rollback policy. Preview allowed only with declared scope; physical-support badge needs hardware evidence. Use existing [release tools](../../tools/verify/) and freestanding gate, not new generic tool duplication.

## 7. Device and IoT/robotics capability packs

Use current [hardware capability packs](../architecture/hardware-capability-packs.md), [driver roadmap](DRIVER-ROADMAP.md) and [robotics roadmap](industries/robotics.md). A shared device API is not evidence of hardware availability; per-target capability catalogue and unsupported paths are mandatory. Board pinmux/reserved pins (including flash/PSRAM and strapping) are revision-specific. Pin leasing/clock/reset, DMA ownership, device discovery, and lifecycle integrate existing drivers and services; do not put device policy inside kernel.

| Stage | Candidate libraries/peripherals | Demo / proof |
|---|---|---|
| D0 native | UART, monotonic time, timers, watchdog, panic; memory probe | serial banner with actual source/build/target identity, tick progress and timeout, reset reason, stack guard |
| D1 board I/O | GPIO input/output, pinmux, I2C/SPI/UART, ADC candidate, PWM/LEDC/MCPWM candidate, counters; real hardware where required | supervised LED/logic-level fixture and sensor logger; authorized pin ownership, missing device, timeout, disconnect, no cross-channel ownership, bounded queues |
| D2 data | storage partition, flash/cache-safe write/read, replay; DMA/internal buffer lifecycle; optional USB/TWAI/I2S as separate reviewed device tasks | noncritical wired telemetry, bounded logging, CRC and recovery after interruption; TWAI is classic CAN on S3, external transceiver required; no CAN-FD assertion |
| D3 connectivity | independently qualified Wi-Fi/BLE, transport/IP/TLS, optional 802.15.4 only on proper family; optional companion wireless path | no radio claim until native driver dependencies, memory and power tests, authenticated local lab telemetry, negative permission/credential behavior verified |
| D4 robotics | sensor/time calibration, bounded sample queues, abstract actuator diagnostics, companion transport / micro-ROS feasibility | inert bench sensor replay, fault and timeout, revoked authority denial where protected, safe disabled output on fault; no operational flight, vehicle or autonomous control certification |

Explore a qualified C++/Python or ROS 2 companion on existing ARM64/RV64/x86_64 Full MMU target using a versioned diagnostic telemetry contract; micro-ROS integration requires a validated transport/runtime port. No assumption that complete ROS 2 or existing RTOS integration runs on bare-metal Bharat-OS ESP. Keep critical paths internal, independent of network availability, PSRAM/cache and managed runtime. Use [vendor hardware references](../boards/esp32/README.md), [ADR 018](../adr/018-virtual-robotics-device-path.md), [ROS 2 target policy](https://www.ros.org/reps/rep-2000.html), [micro-ROS RTOS support](https://micro.ros.org/docs/overview/rtos/). All robotic hardware testing limited to supervised inert diagnostic fixtures, no autonomous motion or public operation; specialist safety validation is outside this plan.

## 8. QEMU and physical hardware validation

Espressif maintains a QEMU fork with explicit ESP32, ESP32-S3 and ESP32-C3 support. Its [supported-feature matrix](https://github.com/espressif/esp-toolchain-docs/blob/main/qemu/README.md) documents CPU, UART, interrupt matrix, flash, timer groups, some PSRAM and device models; no Wi-Fi, Bluetooth, USB, RMT, GP SPI, I2C, I2S, ULP or general GPIO mux model in the reviewed matrix. GPIO strapping is not full GPIO, optional virtual Ethernet/framebuffer are not real hardware, and S3 cache/translation modeling has caveats. S3 LEDC not supported by that matrix. Verify the pinned fork revision's available machines and supported peripherals; never translate its support checkmarks into Bharat-OS support. S2/C2/C6/H2/C5/C61/P4 are physical-only candidates until a matching simulator is evidenced.

| Candidate | Emulator path | Evidence not established by simulation |
|---|---|---|
| S3R8/N8R8 | pinned vendor qemu-xtensa; ESP32-S3 machine, full flash image, verified memory config | actual PSRAM chip/bandwidth/cache behavior, pins, radio, USB, timing, power, real peripheral I/O |
| original ESP32 | vendor qemu-xtensa / ESP32 machine; separate LX6 image | actual module revision/cache/PSRAM/wireless |
| C3 | vendor qemu-riscv32 / ESP32-C3 machine; separately reviewed ISA/image | real PMP/fault/interrupt/clock, no wireless |
| other variants | matching simulator if verified, otherwise BLOCKED | no generic machine substituted |

### 8.1 Qualification ladder / commands

1. **G0 — read-only discovery:** resolve repository architecture, schema and fixture gaps; check chip/module ID/datasheet/TRM, toolchain version/digest and supported QEMU machine, host install. Freeze named tuple and budget.
2. **G1 — deterministic build:** compiler/ELF architecture, actual link and image, headers, runtime helper closure, linker map including IRAM/DRAM/PSRAM aliases, segment alignment and image capacity. Reject wrong chip/target/call ABI, missing bootloader/image, alias overlap, oversized region and unknown flags.
3. **G2 — emulator boot:** vendor fork version, actual machine name, flash size, native banner from real Bharat entry, trap/IRQ and timer progress, application completion and negative timeout. Retain input image digest, emulator command, serial artifact, expected markers and actual online CPU count. PSRAM simulation may differ; mark unsupported device cases explicitly. Use vendor SDK examples only as emulator/toolchain control, not Bharat-OS evidence.
4. **G3 — physical boot:** physical board identity (photo of module label when available, redact serials), flash ID/capacity/mode, native entry, one active CPU, serial and clock/reset evidence. Use USB-UART or verified USB-Serial-JTAG, matching OpenOCD/GDB; no irreversible eFuse/security operations. Before writing, operator selects confirmed board/port, approves backup/flash plan and recovery path. Independently verify image and actual hardware output; no raw blind flash. Record 10 cold boots and 10 power-cycle/reset runs as **proposed sample gate**; failures block promotion.
5. **G4 — native scheduler/runtime:** real yield/preserved context, monotonic times, timer interrupt/preemption (if enabled), bounded heap/stack, fault path, external installed native C consumer, explicit unsupported APIs. Actual user/protected negative tests only when T2 approved; neither UART banner nor driver stub completes this gate.
6. **G5 — peripheral/PSRAM:** measured usable memory, read/write patterns and quotas, cache-off safety check, real UART/timer/GPIO/ADC/sensor/selected buses, aligned internal DMA, watchdog/timeout/disconnect; simulator coverage separately. Proposed 24 h supervised logger/diagnostics endurance; baseline performance and failure statistics, not production guarantees.
7. **G6 — release:** clean-host build/install, per-target artifact/link proof, hardware matrix, reproducibility, SBOM/attribution/source licenses, known limitations/signatures and migration/rollback. Every named claim has evidence; versioned preview vs separately qualified physical release.

![Dependency-driven ESP32 delivery and evidence gates](../assets/architecture/esp32-native-roadmap.svg)

Existing checks for future implementers; inspect the actual checkout/version and dependencies first:

```sh
./nirmaan doctor
./nirmaan verify --all-boards
./nirmaan test board
python3 tools/sdk/check_sdk.py audit-headers --repo-root . --json
python3 tools/lint/check_freestanding_deps.py --strict --baseline tools/lint/baselines/freestanding_deps.txt
python3 tools/lint/run_freestanding_fixtures.py --format text
python3 tools/agents/verify.py --changed-files <changed-files>
python3 tools/abi/syscall_abi.py --check
python3 tools/check_implementation_maturity.py
python3 tools/run_qemu_matrix.py --headless --smoke --all-arch
```

Windows: use .\nirmaan.ps1 doctor and appropriate existing verifier Python invocation. Use actual installed vendor-tool version to discover syntax (read-only probes before any hardware action):

```sh
# From a pinned vendor-tool environment; no flash operation.
esptool version
esptool --help
esptool --chip esp32s3 image-info <built-validated-app-image>
qemu-system-xtensa --version
qemu-system-xtensa -machine help
qemu-system-riscv32 -machine help
```

Probe actual names from vendor package and help if commands differ. Review the upstream [ESP32-S3 QEMU guide](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-guides/tools/qemu.html) and [C3 QEMU guide](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/api-guides/tools/qemu.html); idf.py qemu control example can check vendor environment but does not execute Bharat-OS. Exact Bharat nirmaan run/flash command is a later implementation acceptance result. Test existing canonical 5 targets unchanged; cross-core changes require repository-mandated additional SMP gate (actual target count) and a separate ESP dual-core check only after SMP work. Do not claim physical qualification from QEMU or code compilation.

### 8.2 Evidence and performance record

One row per board/module revision + chip stepping + compiler/call ABI + board/protection/runtime/profile + SDK/OS source and image/hash + emulator/physical distinction. Store stage statuses PASS/FAIL/BLOCKED/SKIPPED/NOT_RUN separately from maturity REAL/PARTIAL/TEST_ONLY/STUB/UNSUPPORTED. Record tool versions, clocks, flash/PSRAM detected, usable internal budget and map, reset reason, console logs, commands and test result artifacts; actual online CPU count, firmware/build commit, test parameters, sample count, environmental conditions and limitations. BLOCKED if hardware/tool/machine or authority path unavailable; no fake success from source-only, boot marker or mocked device.

Report kernel image and all segments, ROM/cache reservations, real IRAM/DRAM/PSRAM capacity and peak/pools/stack high-water, startup to first native app marker, reset/watchdog, timer jitter/latency and worst observed, sample loss, CPU utilization and heap fragmentation. Compare on same board, frequency, workload, compiler and logging policy; optional vendor RTOS baseline measured separately, not equivalence claim. Set numeric regressions from measured baseline, no "faster than FreeRTOS/Linux" guarantee, no hard real-time claim from average/QEMU.

## 9. Work breakdown, ownership and roadmap

Parent **BH-ESP-WP-001** is this proposed roadmap. Suffixes 001A–001M represent future agent-sized groups; break each into smaller PRs. Estimates are *engineering planning ranges* with one experienced owner per lane, not commitments. All start PLANNED. No process/thread/kernel changes in this document PR. Shared files and RISC-V require named owner reservations and review.

| Package | Scope / likely owning layer | Dependencies and exit criterion |
|---|---|---|
| 001A discovery (2–4 d) | read-only tree/board/vendor/toolchain/QEMU inventory, docs and offline fixture plan | exact N8R8 revision candidate, source references, gap list, unsupported state and owner reservation; no implementation |
| 001B board/manifest design (3–7 d) | future board schema/manifest, memory alias/reservation model, linker and tests; BSP owner | after 001A; accepted ADR where public/protection contract changes; schema negatives/flash/PSRAM geometry, no fabricated origins; no existing target changes |
| 001C host/toolchain+packaging (5–10 d) | ESP toolchain/resolver, vendor tool lock, elf2image and package dry-run fixture, tests; delivery/SDK owners | after 001A/B agreed; actual object/link format proof, reject wrong chip/type/offset/oversize; no physical flash by planner |
| 001D Xtensa boot/console (10–20 d) | existing Xtensa arch scaffold, new board/SoC glue/approved UART; architecture owner | 001B/C; valid app image, actual native entry/UART/exception diagnostics in emulator, physical separately; no common kernel changes without owner |
| 001E timer/interrupt/memory/PSRAM (10–20 d) | port-local HAL, board/driver ownership, memory alias and cache-safe sections | 001D; timer IRQ and monotonic evidence, link budget, SRAM test, PSRAM failure case; no scheduler changes yet |
| 001F native scheduler/context/ABI (10–25 d) | Xtensa arch context and existing native runtime linkage, coordinated scheduler/ABI owner | 001D/E; real context and one CPU tests, explicit no-protection/native direct scope, protected stage separate approved ADR; no fake user-mode |
| 001G ESP SDK compact preview (5–12 d) | SDK installed native C consumer, portable host toolchain, packaging/SDK docs; BH-SDK-PROD liaison | 001C/F; external C real completion, host/native/ABI mismatch negative tests, license evidence |
| 001H hardware & peripherals (10–25 d + lab) | physical N8R8 first, safe UART/GPIO/timer/sensor/storage/dma fixtures; BSP/driver owners | 001D/E/F; confirmed board/flash/PSRAM, physical logs/power/reset, device support matrix, no PWM/USB owner conflict |
| 001I IoT/robotics SDK (10–20 d) | existing authorized sensor/service clients, noncritical replay/diagnostics, wired companion first | 001G/H; capability-negative tests on protected profile or explicit trusted-only, bounded resources, hardware/simulation clearly separated |
| 001J LX6/S2 portability (10–25 d per variant) | independent board/SoC/arch configs, toolchain/ISA mapping, memory profile | after S3 baseline and owner review; separate proof per chip, no reuse S3 qualification |
| 001K ESP RISC-V track (10–25 d per variant) | C3 first, SoC-specific boot/timer/IRQ/linker, use existing RV32 architecture interfaces | RV32 owner approval and active work clear, no changed common RV32 files without review; C3 vendor QEMU + physical evidence; broader families wait |
| 001L protection/SMP advanced research (separate estimate) | accepted protection and SMP ADRs, context/state, core local/ownership and IPC, cache/PSRAM/DMA isolation | 001F/H; actual T2/T3 enforcement tests/negative failures, unchanged canonical 5-target + SMP gates; explicitly not first port |
| 001M product hardening/release (10–20 d ongoing) | signed/validated release, rollback lab, toolchain lock, per-tuple catalogue and evidence | relevant G0–G6; never release all family members by association; unresolved prerequisites BLOCKED |

### 9.1 Suggested programme windows

| Wave | Time from approval (illustrative, multiple owners) | Review exit |
|---|---|---|
| W0 | Weeks 1–2 | 001A, 001B design, 001C audit: reviewed tuple, no competing files, budget/loader plan |
| W1 | Weeks 3–6 | 001B/C then 001D: schema/fixtures and distinct native boot candidate with UART |
| W2 | Weeks 6–12 | 001E/F: interrupt/time/memory/context, trusted UP runtime, cache-off proof plan |
| W3 | Weeks 10–18 | 001G/H: installed C consumer, physical S3 N8R8 and peripheral diagnostic evidence |
| W4 | Months 4–6 | 001I and 001J feasibility, 001K C3 only with RV32 owner's availability |
| W5 | Month 6+ | 001L separate security/SMP feasibility, other chip variants, 001M independent preview/physical pack releases |

S3/UP trusted direct platform can be released as narrowly labelled preview when its gates pass, without waiting for Xtensa SMP, RISC-V, GUI or wireless. Do not release as a production-protected platform without actual isolation; use test evidence and board availability for schedule rebaseline.

### 9.2 First implementation assignment for Antigravity (safe initial task)

**BH-ESP-WP-001A** only: 2–5 hour bounded audit first. From current developer, run task router if available, inspect existing Xtensa scaffold, board/target schema, linker and SDK tooling; record exact files, vendor official refs, board N8R8 identity, actual installed compiler/QEMU probes or BLOCKED. Produce a non-code review/gap report under docs/reviews naming the subsequent PR scopes, 256 KiB/8 MiB budgets as proposed not measurements, and unresolved architecture/ownership decisions. Include a proposal for negative fixtures (invalid ESP image, alias overlap, wrong chip/ABI, unavailable emulator). **No kernel, scheduler, CPU/thread, GUI, RV32, ARIES, toolchain defaults, schema or target YAML edits.** Do not open competing parallel PRs touching shared architecture, CMake, linker generator, native libc/SDK CMake or PWM/USB drivers.

After 001A, reserve:
- BSP/packaging owner for 001B/C (schema/linking/host utilities once reviewed, no board implementation in active RV32 areas).
- Xtensa port owner for 001D/E/F in Xtensa-specific files; any common code dependency is reported as separate reviewed task, never direct edit inside this lane.
- SDK/quality owner for installed consumer/fixtures after contract approved; hardware owner for 001H when board available.
- Existing RV32 and CPU/thread/SMP owners approve 001K/L before any common file edits. Track active branches and changed files, not just public PR listing. GUI stays out until a separate future board/display owner task.

### 9.3 Release decision checklist

Check all relevant repository linters, freestanding compile/link/symbol audit and canonical architecture matrix; physical/simulated evidence separate. Require actual flash/PSRAM detection, verified board-specific limits and native execution; no source-only support claims. Document every unsupported feature (especially flash security, wireless, protected apps, dual core, GUI), software licenses and source provenance. A future hardware release publishes distinct tuple support and clear install/debug/recovery instructions. Known critical native linking/ownership errors, unverified permissions, unsafe cache-off use or wrong platform image block promotion.

## 10. Reference catalogue

See [illustrated ESP32 board guide](../boards/esp32/README.md) for official board pictures, schematic/pinout references and physical identity checklist. Use exact revision and package versions when implementing.

| Area | Official / primary reference | Use |
|---|---|---|
| S3 chip and memory | [ESP32-S3 datasheet](https://www.espressif.com/sites/default/files/documentation/esp32-s3_datasheet_en.pdf), [ESP32-S3 TRM](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf), [WROOM-1/1U datasheet](https://www.espressif.com/sites/default/files/documentation/esp32-s3-wroom-1_wroom-1u_datasheet_en.pdf) | validate chip, RAM/flash, privilege, alias windows, IRQ/timer/cache, boot and pin ownership |
| S3 N8R8 board | [DevKitC-1 v1.1 guide](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html), [v1.0 guide](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.0.html) | exact ordering code, flash/PSRAM mode, revision and schematic |
| Family | [chip comparison](https://docs.espressif.com/projects/esp-idf/en/v5.0.8/esp32s2/hw-reference/chip-series-comparison.html), [memory map](https://developer.espressif.com/blog/2024/08/esp32-memory-map-101/), [C3 datasheet](https://documentation.espressif.com/ESP32-C3_Datasheet_en.pdf), [board selection](https://docs.espressif.com/projects/esp-techpedia/en/latest/esp-friends/get-started/board-selection.html) | ISA, capabilities, distinct SoCs and memory budget feasibility |
| Boot & flash | [startup](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/startup.html), [bootloader image](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/system/bootloader_image_format.html), [partition table](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/partition-tables.html), [esptool](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/) | native handoff and verified image/flash layout; no IDF scheduler claim |
| PSRAM and cache | [external RAM](https://docs.espressif.com/projects/esp-idf/en/release-v6.0/esp32s3/api-guides/external-ram.html), [S3 TRM](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf) | restrictions, memory pressure and cache-off closure |
| Toolchains | [IDF downloadable tools](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/tools/idf-tools.html), [Espressif crosstool-NG](https://github.com/espressif/crosstool-NG), [OpenOCD ESP32 fork](https://github.com/espressif/openocd-esp32), [RISC-V ELF psABI](https://github.com/riscv-non-isa/riscv-elf-psabi-doc) | pin actual target compiler/debugger, license and ABI; no unsupported targets |
| QEMU | [S3 guide](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-guides/tools/qemu.html), [C3 guide](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/api-guides/tools/qemu.html), [Espressif QEMU](https://github.com/espressif/qemu), [feature matrix](https://github.com/espressif/esp-toolchain-docs/blob/main/qemu/README.md) | choose verified vendor model/release, unsupported peripherals and actual machine probe |
| Security and device | [ESP-IDF security overview](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/security/security.html), [S3 TRM](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf), [ROS 2 REP-2000](https://www.ros.org/reps/rep-2000.html), [micro-ROS RTOS support](https://micro.ros.org/docs/overview/rtos/) | protection feasibility, lab-only tests, no irreversible hardware action, companion only after port |
| Bharat contracts | [constitution](../../AGENTS.md), [embedded architecture](../architecture/embedded-board-support-framework.md), [board roadmap](HARDWARE-BOARD-ROADMAP.md), [SDK plan](SDK-PRODUCTION-EXECUTION-PLAN.md), [maturity inventory](../../interface/contracts/implementation_maturity.json), [freestanding gate](../reviews/BH-BUILD-P0-009-freestanding-dependency-gate.md) | enforce existing ownership, verification and truthful support claims |

**Immediate decision:** review this roadmap and start only 001A. Neither documentation, SVGs nor vendor reference photos establish ESP32 support. Do not enable a target in the delivery catalogue until it has a validated contract and observed native execution.
