---
title: ESP32 reference boards, identification and validation
status: Proposed
owner: Platform and BSP Working Group (proposed)
last_updated: 2027-01-02
tags: [esp32, esp32s3, xtensa, riscv32, board, hardware, validation]
see_also:
  - ../../roadmap/ESP32-NATIVE-PLATFORM-ROADMAP.md
  - ../../architecture/embedded-board-support-framework.md
---

# ESP32 reference boards — BH-ESP-WP-001

This illustrated companion to the [native platform roadmap](../../roadmap/ESP32-NATIVE-PLATFORM-ROADMAP.md) describes candidate hardware and the evidence required before adding real board manifests. **Not a hardware support claim, wiring diagram or executable flash recipe.** No physical device was tested. The images are linked directly from Espressif's official documentation; the relevant ordering codes, photos, pinouts and schematics remain with their publisher. Images may be blocked by the publisher or GitHub, so each source page is linked.

## 1. ESP32-S3-DevKitC-1 N8R8 — first target

[![Espressif ESP32-S3-DevKitC-1 annotated reference board image](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/_images/ESP32-S3-DevKitC-1_v2-annotated-photo.png)](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html)

*Official Espressif reference image of board family (not a verified photograph of the exact N8R8 module on the user's desk).* Identify the actual module marking and revision before applying pin or memory configuration.

| Specification | Vendor reference / planned treatment |
|---|---|
| Board candidate | ESP32-S3-DevKitC-1-N8R8; alternate module/carrier variants require a different board tuple |
| Module | ESP32-S3-WROOM-1-N8R8; ESP32-S3R8 chip variant with embedded 8 MiB octal PSRAM; module flash 8 MiB quad SPI at 3.3 V per ordering table |
| CPU | dual Xtensa LX7, up to 240 MHz; start Bharat-OS with one active CPU |
| SRAM | nominal 512 KiB internal; usable IRAM/DRAM depends on aliases/cache/reserved regions; 256 KiB proposed working budget (not measurement) |
| PSRAM | 8 MiB physical capacity; volatile/cache-backed bulk data only after initialization and memory tests |
| Flash | 8 MiB physical SPI NOR; native ESP app image and valid loader/partition plan required; do not use flat raw bin |
| Connectivity | 2.4 GHz Wi-Fi, BLE; no native radio proof yet; USB, GPIO, I2C/SPI/UART, TWAI/classic CAN controller and PWM candidates; each has separate driver/electrical/ownership proof |
| Debug | on-board USB-UART; USB-Serial-JTAG path only after exact board/revision and matching debug tools verified |
| Profile | headless, trusted native/direct, initially no PSRAM reliance, no protected apps or SMP claim |

**Official board sources:** [ordering table and v1.0 guide](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.0.html), [v1.1 board guide and schematics](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html), [WROOM-1/1U datasheet](https://www.espressif.com/sites/default/files/documentation/esp32-s3-wroom-1_wroom-1u_datasheet_en.pdf), [S3 datasheet](https://www.espressif.com/sites/default/files/documentation/esp32-s3_datasheet_en.pdf), [S3 technical reference manual](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf).

The manufacturer distinguishes initial and v1.1 revision RGB LED assignments (GPIO48 vs GPIO38), and documents that GPIO35–37 must not be used externally on modules with octal flash/PSRAM connectivity occupying them. Do not hardcode either LED mapping across revisions; reserve flash/PSRAM pins, boot/strapping, debug and other occupied pins in the actual board manifest. The RGB LED is addressable, not a generic discrete LED output; a basic UART/logic fixture is the safer first diagnostic. For actual electronic connection, use the exact board's schematic and electrical specifications; no board power/actuation procedure is provided by this document.

## 2. Original ESP32 / LX6 candidate

[![Espressif ESP32-DevKitC V4 annotated manufacturer photo](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/_images/esp32-devkitc-v4-functional-overview.png)](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/esp32-devkitc/user_guide.html)

*Official image: Espressif ESP32-DevKitC V4 with ESP32-WROOM-32E module. This exact module must not be mistaken for a WROVER PSRAM variant.*

Vendor comparison identifies the original ESP32 Xtensa LX6 and nominal 520 KiB SRAM; available flash, PSRAM and core count vary by chip/module. Start with a separate board identity and compiler configuration. Confirm boot layout, on-chip memory map, vector/IRQ/timer differences and actual selected module. LX6 does not inherit the S3 N8R8 memory map or PSRAM. Reference: [ESP32 DevKitC V4](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/esp32-devkitc/user_guide.html), [Espressif comparison](https://docs.espressif.com/projects/esp-idf/en/v5.0.8/esp32s2/hw-reference/chip-series-comparison.html).

## 3. ESP32-C3 / RISC-V candidate

[![Official ESP32-C3-DevKitM-1 reference photograph](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32c3/_images/esp32-c3-devkitm-1-v1-isometric.png)](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32c3/esp32-c3-devkitm-1/user_guide.html)

*Official image: Espressif ESP32-C3-DevKitM-1. Independent RV32 candidate; not interchangeable with an Xtensa or generic QEMU virt board.*

Vendor documentation identifies a single high-performance RV32IMC core (clock up to 160 MHz), nominal 400 KiB SRAM and PMP regions. Verify specific chip revision, module flash, vendor toolchain ISA/attributes, real interrupt controller, timer and privilege/protection. PMP hardware presence is not a validated native isolated process model. The C3 candidate does not assume PSRAM or Linux. Gate any implementation on active RV32 owner approval. References: [C3 DevKitM-1 guide and schematic](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32c3/esp32-c3-devkitm-1/user_guide.html), [C3 datasheet](https://documentation.espressif.com/ESP32-C3_Datasheet_en.pdf), [C3 QEMU guide](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/api-guides/tools/qemu.html).

## 4. Follow-on variants register

| Candidate | Initial selection criterion | Separate verification |
|---|---|---|
| ESP32-S2 LX7 | identify actual supported single-core board/module | smaller SRAM, no Bluetooth, separate boot/IRQ/pin metadata |
| ESP32-C2/ESP8684, C6, H2 | vendor board revision/toolchain and architecture identified | compact memory and radio distinctions, HP core only first |
| ESP32-C5/C61 | exact datasheet and available board | chip-specific memory, ISA/runtime and connectivity |
| ESP32-P4 | documented high-performance RISC-V development board | separate HP/LP identity, no integrated Wi-Fi/BLE, advanced peripherals and SMP later |

Use the vendor [board selection guide](https://docs.espressif.com/projects/esp-techpedia/en/latest/esp-friends/get-started/board-selection.html), [memory map overview](https://developer.espressif.com/blog/2024/08/esp32-memory-map-101/) and exact variant TRM/datasheet, vendor BSP license, and real debugger/flash path. Do not create fictitious board profiles for processor IP or unavailable modules.

## 5. Physical qualification record (proposed)

| Record | Evidence required |
|---|---|
| Hardware identity | photo of module/carrier/revision (redact serial identifiers if present), actual detected chip/stepping, vendor product code |
| Memory | detected SPI flash capacity/mode and PSRAM type/size, internal usable IRAM/DRAM after reservations, map/alias ledger and measured budget |
| Boot | approved partition/loader configuration, actual ELF→ESP image mapping, verified artifact digests and native entry marker/exit |
| Debug and reset | explicit instrument ID/port, console and symbol version, repeat cold boot/reset results and reset reason, no irreversible fuse edits |
| Peripherals | exact capabilities, board pins/ownership and actual test result, negative cases, clock/timer calibration, sensor/diagnostic fixtures |
| Evidence distinction | source/build/link/emulator/physical results per board tuple; missing hardware or emulation marked BLOCKED, not PASS |

Start with an externally powered development board according to the manufacturer's safe USB/debug documentation and a supervised non-actuating fixture; use actual lab review before any wiring/flash operations. No irreversible eFuse, flash encryption or secure-boot provisioning in bring-up. Preserve known-good recoverability, explicit operator-approved target selection and data backup before any flash writes.

![Original conceptual boot and memory diagram](../../assets/architecture/esp32-native-memory-boot.svg)

**Image provenance:** all three board photos are Espressif documentation assets, linked to the original source (accessed 2027-01-02); no vendor image bytes added to this repository. Original Bharat-OS SVG diagrams are conceptual architecture/roadmap visualizations, not vendor schematic or pinout copies.
