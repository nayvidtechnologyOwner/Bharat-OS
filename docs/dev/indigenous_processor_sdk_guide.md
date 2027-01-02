---
title: Indigenous Processor SDK and Board Qualification Guide
status: Proposed
owner: SDK and Platform Working Groups (proposed)
last_updated: 2027-01-02
tags: [sdk, indigenous-riscv, shakti, vega, board, toolchain, robotics]
---

# Indigenous processor SDK and board qualification

This companion to the [production SDK roadmap](../roadmap/SDK-PRODUCTION-ROADMAP.md) elaborates **BH-SDK-PROD-009**. It is a delivery proposal, not an inventory of production-qualified boards. Vendor specifications describe the hardware; they do not establish that Bharat-OS boots or supports a particular peripheral. The existing [embedded board/linker framework](../architecture/embedded-board-support-framework.md) and repository board manifests remain authoritative for Bharat-OS build configuration.

![Indigenous SDK qualification sequence](../assets/architecture/indigenous-sdk-qualification.svg)

## 1. C-DAC ARIES v3.0 — first embedded SDK target

[![C-DAC ARIES v3.0 development board, official VEGA photo](https://www.vegaprocessors.in/assets/images/aries_V3.png)](https://www.vegaprocessors.in/ariesv3.php)

*Image: C-DAC / VEGA, linked from the manufacturer's [ARIES v3.0 product page](https://www.vegaprocessors.in/ariesv3.php).*

| Attribute | Published specification / Bharat-OS plan |
|---|---|
| SoC / CPU | THEJAS32 / VEGA ET1031, RV32 |
| Clock | 100 MHz (vendor specification) |
| Physical memory | 256 KB SRAM, 2 MB external flash (vendor); existing Bharat-OS [manifest](../../platform/boards/aries_v3/board.yaml) reserves 6 KiB and budgets 250 KiB SRAM for the image and runtime |
| Interfaces | UART, SPI, I2C, PWM, GPIO, timers; check pin multiplexing and board-exposed interfaces in vendor datasheet rather than assuming all on-chip interfaces appear on headers |
| Native SDK | Compact static C/C++; existing manifest specifies soft-float and RV32IM_Zicsr. Validate ILP32 compiler ABI, object attributes, linker budget, boot format and protection properties. |
| Build/debug | RISC-V GCC and LLVM candidate toolchains; permitted flash or debug adapter using the vendor workflow and verified image format |
| Intended demos | Console, monotonic timer, sensor logger, bounded memory; abstract actuator diagnostics only in a supervised inert fixture |
| Current qualification | Board manifest exists. This document does not run the board, emulator or SDK; physical SDK qualification remains **not verified**. |

[![ARIES v3.0 official connector and pinout reference](https://www.vegaprocessors.in/assets/images/aries_v3_pinout.jpg)](https://www.vegaprocessors.in/ariesv3.php)

*Image: C-DAC / VEGA. Use the [official datasheet](https://vegaprocessors.in/files/ARIESv3%200_Datasheet-4.pdf) and current board revision for design and electrical limits. This illustration is not a Bharat-OS wiring or hardware qualification result.*

References: [C-DAC product information](https://cdac.gov.in/index.aspx?id=product_details&productId=ARIESv3.0), [VEGA board page and vendor programming guide](https://www.vegaprocessors.in/ariesv3.php), [board brochure](https://vegaprocessors.in/files/ARIES_V.03-Brochure.pdf), [VEGA Arduino BSP index](https://gitlab.com/riscv-vega/vega-arduino/-/raw/main/package_vega_index.json). Vendor bare-metal/Arduino workflows are reference inputs, not a replacement for the native OS SDK.

## 2. IIT Madras SHAKTI — Yamuna and Ganga FPGA SoCs

[![Digilent Arty A7-100T FPGA development board, reference hardware photograph](https://cdn11.bigcommerce.com/s-7gavg/images/stencil/1280x1280/products/471/2728/Arty_top_600__09303.1670982441.png?c=2)](https://digilent.com/shop/arty-a7-100t-artix-7-fpga-development-board/)

*Image: Digilent Arty A7 product photograph. This is the FPGA development platform, **not a photograph of a standalone Indian-fabricated SHAKTI chip**. The SHAKTI project identifies an Artix-7 100T FPGA board as the GC2025 implementation target; confirm the exact board and bitstream revision.*

| Attribute | Yamuna | Ganga |
|---|---|---|
| Published GC2025 ISA | RV32IMAC | RV64IMAC |
| Physical development platform | Artix-7 100T FPGA | Artix-7 100T FPGA |
| SoC memory per GC2025 specifications | 256 MB DDR; 8 KB Boot ROM | 256 MB DDR; 8 KB Boot ROM |
| Documented peripherals | UART, SPI, I2C, GPIO, PWM, PLIC, CLINT, timers, Ethernet Lite | UART, SPI, I2C, GPIO, PLIC, CLINT, timers, Ethernet Lite |
| Native SDK target candidate | RV32IMAC, ILP32 subject to probe | RV64IMAC, LP64 subject to probe |
| Memory profile | Confirm actual protection/privileged configuration before choosing MPU/PMP or MMU-Lite | Confirm actual MMU, PMP and privileged configuration before selecting Full MMU or other profile |
| Initial proof | FPGA bring-up, UART/time, static native SDK | FPGA bring-up, UART/time, static native SDK; later Linux feasibility |
| Physical SDK qualification | Not verified in this proposal | Not verified in this proposal |

[![SHAKTI C-class core architecture from IIT Madras](https://shakti.org.in/img/latest_cclass_arch.jpg)](https://shakti.org.in/gc2025-shakti.html)

*Image: IIT Madras SHAKTI project; general C-class architecture drawing, not proof that every feature in the drawing is configured in a particular Yamuna or Ganga bitstream.*

Use the [DIR-V GC2025 SoC specifications and bitstreams](https://shakti.org.in/gc2025-shakti.html), [SHAKTI SDK](https://shakti.org.in/shaktisdk.html), [supported FPGA board variants](https://shakti.org.in/ideate-and-build.html), [SDK manual](https://shakti.org.in/docs/user_manual.pdf) and [OpenOCD/GDB tutorial](https://shakti.org.in/learn_with_shakti/asm-debugging-arty100t.html). The general SHAKTI C-Arty100T reference may have different ISA extensions from GC2025 Ganga; do not reuse its compiler flags without verifying the selected bitstream. FPGA device-tool licenses, bitstream identity, debug adapter and board availability require explicit review.

## 3. C-DAC ARIES ALPHA — follow-on robotics/industrial connectivity

[![C-DAC ARIES ALPHA v1.0 board photograph](https://www.vegaprocessors.in/assets/images/ariesalpha.png)](https://www.vegaprocessors.in/ariesalpha.php)

*Image: C-DAC / VEGA, [ARIES ALPHA v1.0 product page](https://www.vegaprocessors.in/ariesalpha.php).*

This is a follow-on board using THEJAS32/VEGA ET1031, with vendor-documented SPI Ethernet and classic CAN controllers and microSD. It is relevant to industrial sensor logging and robotics telemetry. Reuse the ARIES v3 SDK's verified ISA/runtime, but create a separate reviewed board manifest, memory and pin configuration and device capability pack. Do not assume CAN FD, unrestricted network access, interchangeable board pinouts, or working drivers. Begin with standalone sensor and communications diagnostics before any broader device deployment. No physical-board support is claimed here.

## 4. C-DAC VEGA AS1061 and other VEGA cores — board discovery track

[![VEGA AS1061 core block diagram from C-DAC](https://www.vegaprocessors.in/assets/images/course/VEGAAS1061.png)](https://www.vegaprocessors.in/vega-as1061.php)

*Image: C-DAC / VEGA; processor IP architecture diagram, not a physical development board.*

AS1061 is a 64-bit RISC-V processor IP core. The vendor lists RV64IMAFDC, configurable MMU/PMP, JTAG debug, and configurable bus interfaces. Before porting, acquire the actual SoC configuration, silicon or FPGA board documentation, memory map, boot firmware, supported debug interface and rights to use any required vendor files. If Full MMU is present and validated, evaluate the native SDK followed by selected Linux workloads.

References: [AS1061 specifications](https://www.vegaprocessors.in/vega-as1061.php), [AS1061 datasheet](https://vegaprocessors.in/files/DS-VEGA_AS1061%20V1.0.pdf), [VEGA processor family](https://www.vegaprocessors.in/). Additional VEGA variants and SHAKTI E/C-class configurations are candidates only after identifying actual boards, exact ISA extensions and protection configuration.

## 5. Board pack delivery and acceptance

Each proposed board SDK package is composed from the same native SDK/runtime and existing board schema. No new kernel forks, no duplicated libc, and no fabricated board preset names.

| Stage | Work package and output | Acceptance |
|---|---|---|
| IN-1 (inventory) | Map ARIES manifest, vendor datasheets, existing toolchain files, board target YAML, runtime and debug tools. Record actual paths and revisions. | Source references, target tuple and gaps reviewed; no unsupported claim. |
| IN-2 (reference build) | Export ARIES v3 native SDK, link a standalone external C program, audit ELF/flags, link map, stack and SRAM usage. | Clean installed sysroot; no host library dependencies; reject unsupported ISA/ABI or overflow. |
| IN-3 (simulator / hardware) | Use a matching simulator only if verified; then validate physical boot and external app execution. | Real output and exit markers, test environment and board revision; missing simulator/board marked BLOCKED, not PASS. |
| IN-4 (SHAKTI) | Reuse SDK export, add candidate FPGA metadata with platform owner, pin Yamuna and Ganga configurations, qualify actual debug and deployment. | Separate RV32 and RV64 evidence; no unsupported MMU claims. |
| IN-5 (ALPHA / other boards) | Add connectivity-focused pack after verified ARIES baseline; survey additional VEGA configurations and other Indian processors. | Board-specific driver readiness, authorized peripheral lifecycle and negative-path evidence; no reuse of another board's qualification result. |
| IN-6 (release) | Publish per-board signed artifacts, license/SBOM, SDK example scripts, compatibility matrix, known limitations and physical evidence. | Reproducible archive, external developer install, tests, failure handling; no certification claims. |

Execution order follows the existing PROD-009 work package and its dependencies rather than introducing conflicting implementation tickets. Target work must be coordinated with active RV32/ARM32, board, boot and service owners. Read-only board discovery and SDK packaging planning can proceed independently. Any architecture or public contract change requires the repository's ADR/contract procedure.

## 6. Developer evidence and image provenance

For each hardware claim, retain vendor document revision, board and bitstream revision, compiler and SDK version, target tuple, loader/firmware, exact build command, link/map evidence, serial execution logs, tests and observed peripheral availability. Distinguish compile-only, simulated and physical results; separate trusted RT targets from protected userspace. Refer to [SDK developer guide](sdk_guide.md) for current build commands and [production roadmap](../roadmap/SDK-PRODUCTION-ROADMAP.md) for dependencies and release gates.

All vendor photographs/diagrams above are external reference images linked to their original publisher; their rights remain with the publishers. They are not copied into or relicensed by the Bharat-OS repository. GitHub or a vendor can block or change external rendering, so each original page remains linked as a fallback. The local qualification and SDK architecture SVGs are original explanatory diagrams, not vendor schematics or board pinouts.

