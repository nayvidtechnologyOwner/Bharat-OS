---
title: Bharat-OS Production SDK Engineering Execution Plan
status: Proposed
owner: SDK and Developer Experience Working Group (proposed)
last_updated: 2027-01-02
tags: [sdk, toolchain, execution-plan, qualification, language-runtime, indigenous-riscv, robotics]
see_also:
  - SDK-PRODUCTION-ROADMAP.md
  - PERSONALITY-SYSCALL-ROADMAP.md
  - HARDWARE-BOARD-ROADMAP.md
  - PRODUCT-DELIVERY-ROADMAP.md
  - ../dev/sdk_guide.md
  - ../dev/indigenous_processor_sdk_guide.md
---

# Bharat-OS Production SDK Engineering Execution Plan

## 1. Decision and scope

This is the implementation companion to the [production SDK roadmap](SDK-PRODUCTION-ROADMAP.md), not a second roadmap or an assertion of implemented features. Keep the original 17 BH-SDK-PROD identifiers, ordering, qualification gates G0–G6 and named dependencies. The suffixes A/B/C below are proposed PR-sized deliverables, not issued tickets. Resolve overlap with current PRs before assignment.

**Goal:** external developers can install a versioned toolchain and SDK without the kernel source, choose a validated target, build an application, inspect/sign/package it, run it on Bharat-OS and debug it. One platform serves workstation, mobile, embedded, industrial and civilian robotics/inspection applications without fragmenting the OS. A separately installed native SDK is the primary product; each compatibility ecosystem is a separately qualified pack.

![SDK architecture](../assets/architecture/sdk-production-architecture.svg)

- **Native first:** C with GCC and Clang; C++ progressively from compact freestanding to hosted subsets.
- **Foreign ecosystems:** POSIX source compatibility on native services; same-ISA Linux ELF; Android NDK/Bionic then ART; Windows PE/NT/Win32. Never treat them as interchangeable sysroots.
- **Managed languages:** first C#/.NET, Java and Python through proven personality/runtime combinations; native ports after substrate validation, not merely compiler invocation.
- **Indian processors:** C-DAC VEGA/THEJAS/ARIES and IIT Madras SHAKTI; one board pack per real SoC, board and firmware revision.
- **Robotics SDK:** capability-mediated device clients, bounded runtimes, sensor replay, companion interoperability and supervised inert bench verification. Simulation-only until physical qualification; no flight or deployment claim.
- **Host productivity:** Windows 11 native, Windows/WSL2 and Linux x86_64 first; Linux ARM64 and macOS only as independently qualified hosts. Visual Studio/MSVC is a Windows PE toolchain and IDE/host consumer; GCC/Clang produce native Bharat ELF. If “VCC” means a distinct compiler, record its identity/license in PROD-001 rather than assuming support.

### 1.1 Baseline as of 2027-01-02

Source review at [developer 29fcf958](https://github.com/CloudCarpentry/Bharat-OS/commit/29fcf9587c148f6ab8ab64a7126d89a783f70b99), after [PR #1564](https://github.com/CloudCarpentry/Bharat-OS/pull/1564). No build or execution results are inferred. The subsequent developer commit [c9b20d31](https://github.com/CloudCarpentry/Bharat-OS/commit/c9b20d31c98075fc44c61515925f4bb0ae01dc5b) adds the freestanding dependency/native linkage gate; integrate it rather than creating another auditor.

| Baseline evidence (source only) | Reuse, do not reinvent | Immediate gap |
|---|---|---|
| [Standalone SDK](../../interface/sdk/README.md), [CMake project](../../interface/sdk/CMakeLists.txt), [tests](../../interface/sdk/tests/) | HOST/NATIVE backends; Bharat::sdk CMake export; installed-header, native ELF, relocated consumer, thread/HMEM tests | Installed app execution for exact native target; C++ and missing compiler variants |
| [SDK tools](../../tools/sdk/), [guide](../dev/sdk_guide.md) | bh-clang, build_sysroot.py, check_sdk.py, manifest/hash checks | Cross-host installation, compiler selection, per-tuple evidence; unify instead of adding competing wrappers |
| [Toolchains](../../delivery/cmake/toolchains/) | x86_64/ARM64/RV64 GCC/LLVM files, ARM32/RV32 ELF files, riscv64-shakti-elf.cmake | Audit exact configured ISA/ABI/CRT and supported compiler combinations; existence is not a qualified toolchain |
| [Maturity inventory](../../interface/contracts/implementation_maturity.json) | REAL/PARTIAL/TEST_ONLY/STUB/UNSUPPORTED authority | Reconcile libc TLS/errno claims with SDK threads documentation; Windows PE startup and Win32 runtime not implemented in inventory; device SDK stubs require service-backed evidence |
| [Board framework](../architecture/embedded-board-support-framework.md), [boards](../../platform/boards/) | Board manifests, generated linkers, ARIES v3 existing metadata and validation | Board-specific external application link, loader/debug/flash, real peripherals, physical proof; no SHAKTI board support inferred from toolchain name |
| [BH-BUILD-P0-009 freestanding dependency gate](https://github.com/CloudCarpentry/Bharat-OS/blob/c9b20d31c98075fc44c61515925f4bb0ae01dc5b/docs/reviews/BH-BUILD-P0-009-freestanding-dependency-gate.md) (subsequent developer commit) | Context-aware static ownership/header checks, compile/link fixtures and native artifact auditor | Apply the existing checker to native SDK compile metadata and final installed-consumer link boundaries; listed historic findings are debt, not new exceptions. |
| [Release tools](../../tools/verify/) | Product SBOM, provenance, license/vulnerability and release-bundle generators/verifiers | Integrate SDK artifacts as their own signed release products; do not claim real inclusion from synthetic tests |
| [Personality backlog](PERSONALITY-SYSCALL-ROADMAP.md) and [device contract](../adr/018-virtual-robotics-device-path.md) | Existing ownership and service protocols | Gate SDK/POSIX/foreign runtime work on actual substrate; no new authority doubles |

Use the [repository constitution](../../AGENTS.md) and task router. The attached historic gap-analysis/project structure are direction, not current status: source, build and execution truth from the repository win. Do not change maturity JSON in this planning PR.

## 2. Architecture and product contracts

### 2.1 SDK product layers and intended packaging

The following is a proposed **installed distribution layout**, not a request to restructure the source tree. Names and schema must be reviewed with existing SDK and Nirmaan owners before implementation.

```text
bharat-sdk/<release>/<host-os>-<host-arch>/
  bin/                         compiler drivers and host utilities
  catalog/                     signed target catalogue + compatibility data
  toolchains/                  pinned GCC/LLVM or external vendor-tool references
  targets/<tuple-id>/
    manifest.json              provenance, ABI, capabilities, hashes
    sysroot/                   only this target's headers/libraries/CRT
    cmake/                     relocatable toolchain + BharatSDK config
    pkgconfig/                 target-specific search paths
    linker/                    generated or reviewed board/application linker inputs
    runtime/                   selected runtime/loader artifacts or references
    templates/                 example external applications
    symbols/                   symbol/debug data (separate optional download)
    evidence/                  test index and release scope
  docs/ licenses/ sbom/         versioned guide, license + product evidence
  packs/                       independently versioned optional ecosystem packs
```

A target is the intersection of host OS/ISA, target ISA/extensions/endian, calling convention/float ABI, personality, board revision, memory backend (MMU_FULL/MMU_LITE/MPU/PMP), execution policy, libc/runtime, compiler + linker version, ABI version/hash, loader/package format and capability availability. Reject combinations absent from the catalogue. Compiler binaries and build generators run on the **host**; libraries and application images are **target** artifacts. Never infer board capability from CPU name or fall back to host libc.

Maintain existing source layer ownership: public API under interface/sdk and stable contracts under interface; native runtime/libc under core/lib; personality handlers under core/personalities; authorized resource policy under core/services; hardware under core/drivers, core/arch, core/hal, platform; target composition under delivery. No public header includes kernel-private types. New public operation/rights/ownership/validation contract requires accepted ADR and update to architecture/CONTRACTS.md before implementation. No new syscall numbering or duplicated libc.

### 2.2 Compiler contract

| Target | Native toolchain candidates | Qualification checks (per compiler/version) |
|---|---|---|
| x86_64 | GCC and GNU binutils; Clang/LLD | ELF64 machine, SysV ABI where configured, stack alignment, relocations, no unexpected red-zone or ISA assumptions; CRT, TLS, code model follow native ABI |
| ARM64 | aarch64 GCC; Clang/LLD | AArch64 ABI, stack alignment, FP/SIMD context only when supported, CRT and TLS |
| RV64 | GCC and LLVM, approved RISC-V flags | Explicit march/mabi, ELF flags and attributes, LP64 family and float ABI, relaxation, atomics/runtime helpers |
| ARM32 | arm GCC and Clang candidate | Approved CPU/Thumb and EABI/float flags, ARM/Thumb interworking, division helpers, linker memory model |
| RV32 | riscv GCC multilib or dedicated RV32; Clang candidate | ILP32 family, exact extensions, soft vs hard float, 64-bit arithmetic helper closure and board SRAM limits |
| Windows PE x64 then ARM64 | licensed MSVC cl/link; clang-cl; MinGW-w64 where ABI/runtime matches | PE machine, image headers/imports, CRT/SEH, calling convention; run separate jobs per runtime, not mixed C++ libraries |

These are candidate compiler families, not new target triples or defaults. Use the actual toolchain files and board manifest; probe target macro/ISA and inspect object attributes. Record compiler/linker path and binary digest, --version, target triple, exact args, sysroot path, include resolution and library map. Check freestanding linkage with approved -nostdlib where applicable; check compiler-emitted helper calls (e.g. 32-bit division, atomics, memcpy). Reuse the BH-BUILD-P0-009 checker and artifact auditor with the authorized native SDK/application layer and actual architecture, including compiler metadata and real link closure; an archive inventory alone does not prove closure. Do not let configure-only static try_compile stand in for actual executable link.

MSVC target support stops at supported Windows/PE architectures and APIs; no promise of native ELF generation or RISC-V MSVC. clang-cl uses Microsoft-compatible frontend/ABI where selected, not an alias for native bh-clang. On Windows provide PowerShell/cmd and Visual Studio-hosted CMake workflows; WSL cross-build is a separate host tuple.

### 2.3 Runtime and library contract

| Pack | First library/API scope | Later / gated |
|---|---|---|
| Native Core | console, logging, clocks, sleep, process exit, system info, bounded thread/IPC/capability and memory surfaces where verified; stable C ABI | full filesystem/network/device services, dynamic loader, richer GUI/audio |
| Compact Native | static C and compact C++ support; no hosted CRT dependencies; stack/heap budgets and optional no-heap-after-init | only features possible under memory/protection profile |
| POSIX | documented source subset of libc, time, file, thread and synchronization functions | sockets, processes, PTY and further semantics on enabled services, no certification promise |
| Linux | pinned glibc OR musl, static first then dynamic ELF interpreter | broader signals/ioctls, networking, desktop workloads; separate sysroot per libc |
| Android | pinned NDK Clang/Bionic executable on compatible Full MMU | Binder, ART, JNI, APK lifecycle, permissions, display/audio/input |
| Windows | matching PE headers/import policy, chosen NT/Win32 user-mode runtime | broader Win32, GUI and selected .NET workloads after actual guest evidence |
| Native managed | language bindings over reviewed C ABI, interpreter/AOT feasibility | native runtime ports, GC, JIT, extension ecosystem only after substrate gates |
| Robotics | typed native device clients; host replay, units/time metadata and diagnostics | qualified buses and peripherals, companion ROS 2/micro-ROS adapters, separate physical proof |

FFI contract: versioned C functions; explicit fixed-width wire types, layout assertions; process-local buffers with lengths/ownership and safe error conversion; no raw pointers, ownership shortcuts, fabricated capability values or kernel-private headers. Rust/Go/JavaScript are extension candidates, not release requirements for this roadmap.

## 3. Work packages — PR-level implementation and acceptance

Every item initially PLANNED, even if related source exists. Sizes are estimated person-days of focused engineering, excluding wait for cross-layer prerequisites, hardware procurement and upstream patches; refine after inventory. Do not schedule conflicting file changes concurrently. Each subtask can be reduced to one small PR; a work package closes only when all relevant gates pass.

### P0: trustworthy catalogue, portable toolchain and native core

| ID / proposed owner / effort | Deliverables in sequence | Dependencies and definition of done |
|---|---|---|
| **PROD-001** Catalogue/evidence; SDK tooling; 2–4 d | A: inventory real target YAML, presets, SDK exported headers/symbols, tests and maturity references. B: versioned catalogue/evidence schema with capability and unsupported reasons; deterministic generator in tools/sdk. C: fixture tests and status report, compare open SDK PRs. | None. Reject duplicates, wrong ABI/backend, dangling evidence, missing/contradictory state, unknown IDs. Same input yields byte-identical output. Generated report stays in build artifacts. No ABI or platform edits. |
| **PROD-002** Toolchain resolver; SDK host tooling; 5–10 d | A: compiler probe and version/hash lock, reuse delivery toolchains; explicit external tool path and sysroot. B: Windows cmd/PowerShell and Linux/WSL entrypoints sharing resolver; paths with spaces/non-ASCII, clean environment and error messages. C: offline fetch/cache/install verification (review download policy); test wrong compiler, missing tool, tampered package, HOST/NATIVE mismatch. | 001 catalogue contract agreed. G0/G1 partial. Run identical fixture on native Windows and Linux/WSL; record missing compiler as BLOCKED. No global flag changes. |
| **PROD-003** Native C sysroot and CRT; SDK/runtime liaison; 10–20 d | A: baseline existing SDK install for all five ISAs; locate startup/CRT, ABI headers, linker inputs and compiler helper libraries. B: map approved GCC/LLVM configurations by tuple, static link sample, produce object attributes/maps and header-origin report. C: relocate SDK and build outside checkout with no ambient host includes; negative wrong ABI and duplicate/unresolved symbols. | 001/002 identity contract; authoritative runtime and ABI. G1. Five canonical native architectures and separately ARM32/RV32 MPU candidates. No new generic string/memory functions, no weak stubs. If runtime gap found, issue owner-scoped dependency. |
| **PROD-004** External app guest harness; quality/SDK examples; 5–12 d | A: existing launcher/evidence review; design external installed consumer fixture, reproducible expected output and exit. B: build artifact outside repo, package using existing image/authority route, execute expected binary under matching guest. C: stale manifest, bad ABI/image, unauthorized load, wrong output, exit/timeout and missing emulator negative cases. | 003 link; existing loader/process authority. G2 actual guest output; successful OS boot alone is insufficient. All supported rows report executed guest or reason, no direct kernel-test shortcut. |
| **PROD-005** Native APIs and POSIX prerequisite closure; SDK and service owners; 15–30 d plus dependencies | A: per-function map to UAPI/authority, existing error/cleanup semantics and profile availability. B: integrate only existing approved service clients and libc; confirm TLS, per-thread errno, clock and thread behavior. C: guest positive/negative capability, revocation, malformed input, quota, lifetime and cancellation tests. | 003/004; BH-SC-NATIVE-003, FS-004, POSIX-005 and other owner tasks. G3. An unavailable feature returns explicit unsupported; do not edit service or kernel outside reviewed dependency PR. |

### P1: production C/C++, release tooling, compatibility and Indian boards

| ID / owner / effort | Deliverables in sequence | Dependencies and definition of done |
|---|---|---|
| **PROD-006** C++ SDK; runtime maintainers; 10–20 d | A: selected C++ standard and freestanding profile: constructor/destructor, static initialization, new/delete, basic templates, deterministic failure. B: choose one supported standard-library/builtins pairing per tuple; hosted strings, containers, algorithms, threading incrementally. C: independently gate exceptions/unwind/RTTI/TLS/shared libs, FFI tests across GCC/Clang, footprint report. | 003/004/005 as applicable. C++ test actually runs in guest; no unsupported exception feature or mixed C++ ABI. Compact profile has explicit flags and limits. |
| **PROD-007** Release package and developer experience; release/tooling; 8–15 d | A: package inventory, versions, lock, relocation and offline checks. B: reuse product SBOM/license/provenance/release evidence tools; signed manifest, verification, rollback and clean-host CI. C: CMake/Make templates, VS Code; Visual Studio CMake host workflow; debug with symbol identity, quickstart and troubleshooting. | 001/002, gate actual 003/004/006 candidates before release. G0/G6. External fresh install, tamper/upgrade/rollback negative tests. No proprietary tool redistribution without rights. |
| **PROD-008** POSIX + Linux SDK; compatibility owners; 15–30 d plus dependencies | A: per-POSIX-function matrix by memory/backend, expected errors; same source native/host tests. B: separate pinned static musl/glibc sysroots, ordinary executable fixture on approved same ISA. C: dynamic linker/interpreter and shared libraries, thread/files/network/term tests and differential reference Linux. | 005, BH-SC-FS-004/POSIX-005/LINUX-006/007/NET-008/TERM-009/QUAL-018. G4. Named static then dynamic workloads, semantic comparison with pinned reference. Native ABI untouched. |
| **PROD-009** Indigenous BSP/SDK packs; platform and SDK owners; 15–30 d plus hardware | A: existing ARIES v3 board SDK audit, pin vendor data and toolchain/board ID. B: validate board external compile/link/memory and simulator if matched, physical boot + console/time/sensor under authorized owner. C: split Yamuna RV32, Ganga RV64 and ARIES ALPHA candidates into separate records and PRs; future VEGA IP only after specific board configuration. | 001/003/004 plus BH-BSP owner gates; see section 5. G5. No platform, RV32 or target file modifications without active owner's approval. |
| **PROD-010** Native robotics clients and demos; SDK/device owners; 10–20 d | A: map existing sensor/actuator UAPI to C client and host replay fixtures; no fake native completion. B: real authorized guest device data path, timestamps/units, stream lifecycle, timeout/revocation and disconnect. C: bounded diagnostic dashboard/log replay, resource and fault report; only inert fixture after hardware gate. | 005/009 when applicable, ADR 018 + device owners. G3/G5. HOST simulator clearly distinct from NATIVE; no raw access or duplicate protocol. |
| **PROD-011** Robotics ecosystem companion; middleware owners; 8–15 d feasibility | A: select pinned ROS 2 distribution and middleware for validated companion; cross-build C++/Python message sample. B: check micro-ROS/RTOS transport adapter feasibility on compact targets; resource budgets and reconnect handling. C: host/guest/bench diagnostics, interoperability and isolation between RT and GP domains. | 008/010 and actual transport/clock support; CPython pack when needed. G4/G5. No assertion of upstream ROS support, control-loop guarantees or deployment safety. |

### P2: Android, Windows, managed runtimes and LTS

| ID / owner / effort | Deliverables in sequence | Dependencies and definition of done |
|---|---|---|
| **PROD-012** Android SDK/NDK; Android owner; 20–40 d plus service work | A: pin NDK/API/ABI, external C executable and Bionic loader/TLS semantics. B: Gradle/JNI integration, Binder/service adapter qualification through existing owners. C: ART/selected APK, manifest permissions, lifecycle, input/display/audio only where proven. | 008 and BH-SC-ANDROID-010/BINDER-011/ART-014. G4. NDK hello != APK; first x86_64/ARM64 candidate, RISC-V research only. |
| **PROD-013** Windows SDK; Windows personality owner; 20–40 d plus loader/runtime | A: choose legal dependency path, PE/COFF x64 and import surface, separate MSVC/clang-cl/MinGW fixtures. B: run minimal PE console program under verified loader/NT authority, actual object/thread/file semantics. C: selected ARM64 and Win32 workloads once prerequisites pass; GUI and .NET separately gated. | BH-SC-WIN-012/013/015 and VFS/VM/loader dependencies. G4. Malformed PE, wrong architecture, missing import and invalid handle fail closed; no native ELF/Windows ABI mix. |
| **PROD-014** Python SDK/runtimes; language owner; 10–25 d | A: host generators and pinned CPython on qualified Linux Full MMU; stdlib subset exercising files/threads/time. B: C extension compiled for matching ABI + wheel metadata, native C FFI with ownership/permissions. C: native CPython port feasibility; separate MicroPython constrained interpreter profile with measured allocation/stack limits. | 008/005 and supported runtime requirements. G4. Real interpreter/extension guest result; no reuse of incompatible host wheels; explicitly non-critical scripting. |
| **PROD-015** Java SDK/runtimes; language owner; 15–30 d feasibility | A: pin OpenJDK supported target, build and run bytecode/JAR under Linux personality; GC/thread/file examples. B: JNI library and native interface/lifetime tests; Maven/Gradle dependency policy. C: evaluate native interpreter/JIT port; document VM/TLS/signals/safepoints/W^X and unsupported architecture. | 008/005; JIT requires reviewed VM/architecture support. G4. Host javac or Java bytecode generation not execution evidence. |
| **PROD-016** C#/.NET SDK; language owner; 15–30 d feasibility | A: pinned .NET runtime on validated Linux x64/ARM64; console, async, threads/GC, file cases; dotnet build and NuGet lock. B: native C P/Invoke sample, buffer/error ownership and safe cleanup; NativeAOT feasibility profile distinct from JIT. C: native/Windows/Android runtime dependent packs only after exact target OS ABI passes. | 008/005 (013 or 012 for corresponding personality); G4. NativeAOT still needs target runtime and OS services; no unsupported RID or general Windows GUI promise. |
| **PROD-017** LTS/release qualification; release and quality owners; 10–20 d ongoing | A: freeze supported catalogue and regression baselines, critical vulnerability and distribution review. B: independently reproduce/install/release each pack; ABI diff, migration and rollback exercise. C: support policy, deprecation, issue triage and signed maintenance releases. | 007 plus the relevant per-pack G0–G6 evidence; do not wait for all ecosystem research before qualified Native Core delivery. |

## 4. Calendar, dependencies and agent allocation

![Phased SDK roadmap](../assets/architecture/sdk-production-delivery-roadmap.svg)

The following relative windows refine the existing roadmap; they are **planning targets**, assuming 3–4 parallel owners and sufficient kernel/service and board availability. Single-agent execution is sequential and will extend these windows. Estimates exclude upstream runtime engineering, procurement and certification. Rebaseline at each gate; no committed dates.

| Wave | Window from approval | Parallel tracks | Reviewable exit |
|---|---|---|---|
| W0 | Weeks 1–3 | 001 catalogue/schema; 002 read-only probe; 004 design; 009 board inventory | approved identity schema, known gaps, first clean HOST consumer |
| W1 | Weeks 3–8 | 002 portability; 003 native sysroots; 004 external guest harness | first confirmed external native C guest, five-ISA build evidence and explicit gaps |
| W2 | Weeks 5–10 | 005 scope/API closure via service owners; 007 package design; 009 board audit | native coverage/denial report, installed package smoke |
| W3 | Weeks 8–16 | 006 C++; 007 candidate release; 008 POSIX/Linux static feasibility | Native Core release candidate for qualified rows only |
| W4 | Weeks 10–22 | 008 dynamic/selected apps; 009 physical boards; 010/011 safe simulation/companion | independently qualified POSIX/Linux and Embedded/India or Robotics candidate packs |
| W5 | Months 5–9 | 012 NDK/ART; 013 PE/Win32; evaluate managed runtime requirements | named Bionic/PE workload, no broad app compatibility claim |
| W6 | Months 6–12+ | 014/015/016; 017 release policy and candidate LTS | named guest language/runtime tests, independent signed releases, maintenance readiness |

Dependency graph (arrows require the relevant output, not every feature of the parent):

```mermaid
flowchart TD
  A["001 catalogue"] --> B["002 host tools"]
  A --> C["003 native C sysroot"]
  B --> C
  C --> D["004 guest harness"]
  D --> E["005 native API"]
  C --> F["006 C++"]
  D --> F
  E --> F
  B --> G["007 packaging"]
  D --> G
  F --> G
  E --> H["008 Linux/POSIX"]
  C --> I["009 board packs"]
  D --> I
  E --> J["010 robotics clients"]
  I --> J
  H --> K["011 companion"]
  J --> K
  H --> L["012 Android"]
  E --> M["013 Windows"]
  H --> N["014 Python / 015 Java / 016 .NET"]
  G --> O["017 per-pack release"]
  H --> O
  I --> O
  K --> O
  L --> O
  M --> O
  N --> O
```

The diagram expresses release inputs per pack: 017 Native Core needs only the relevant 001–007 results; later pack promotion requires only its applicable dependencies. 009 board work gates physical robotics, not HOST replay. Android/Windows and managed ports are not blockers to Native Core.

### 4.1 First sprint (small PRs for currently active agents)

| Order | Assignment | Safe owned scope | Expected output |
|---|---|---|---|
| 1 | 001-A/B (lead, 1–3 d) | tools/sdk inventory design, docs and fixture tests, no shared CMake/runtime edit | catalogue identities, schema draft, list of mismatches and sources |
| 2 | 002-A (after schema review, 2–5 h audit) | read-only compiler/host probe and fixture files agreed with lead | actual file/flag matrix and Windows wrapper design, no global changes |
| 3 | 004-A (2–5 h audit) | quality/tests/sdk and example/harness design only | guest runner contract, expected/negative evidence; no loader changes |
| 4 | 009-A **or** 010-A (2–5 h) | board metadata/vendor source review **or** host-only SDK fixtures; no RV32/platform/GUI/driver/core edits | board gap report **or** host replay test plan |

Use separate PRs; no implementation begins without reservation of file ownership. PROD-001 owns catalogue schema until reviewed; 002 consumes it rather than replacing it; 003 owns shared SDK CMake/sysroot when assigned. Prioritize existing P0 kernel invariants/capabilities/service runtime fixes separately; when unavailable, document blocker, do not create a workaround. A reviewer must check recent open PRs and actual paths before choosing files. If a worker only has two hours, restrict to one A audit or fixture task, not a complete work package.

## 5. Indian processor and embedded delivery

The [illustrated board guide](../dev/indigenous_processor_sdk_guide.md) is the authority for board reference pictures, official pinouts, vendor sources and qualification notes. Reuse its external attribution and original SVG; never treat processor IP or FPGA reference photographs as a supported silicon board.

![Indigenous board SDK qualification](../assets/architecture/indigenous-sdk-qualification.svg)

| Order | Candidate / profile | SDK outputs | Required evidence / stop condition |
|---|---|---|---|
| I1 | C-DAC ARIES v3.0 / THEJAS32 / ET1031; RV32 compact | existing board.yaml + derived ISA/ABI, static SDK, linker-map and memory budget, vendor debug workflow, external sample | official details and actual board revision; SRAM window and reserved memory honored; verify protection support, if absent no protected application claim; physical boot/interface evidence |
| I2 | SHAKTI Yamuna RV32IMAC FPGA | board-specific manifest candidate, pinned vendor bitstream, approved compiler/linker flags and flash/debug adapter | verify actual memory/protection/privilege and bitstream; physical FPGA output and authorized device tests |
| I3 | SHAKTI Ganga RV64IMAC FPGA | reuse RV64 toolchain family; separate memory/boot/debug profiles and runtime pack | validate actual MMU/PMP/interrupt configuration; native first, Linux only after Full MMU proof and same-ISA ABI gate |
| I4 | ARIES ALPHA (connectivity-focused) | independent board pack and transport/driver availability matrix | documented CAN/Ethernet/storage interfaces, actual driver/authority and negative tests; no assumption of CAN-FD or v3 pin compatibility |
| I5 | VEGA AS1061, additional C-DAC/other DIR-V and SHAKTI configurations | discovery register (IP vs SoC vs purchasable board); obtain official datasheet/firmware/revision/license before BSP issue | compile-only cannot be board evidence; add new ISA only through reviewed architecture port |

Each board pack record must contain architecture and privilege features, compiler flags, memory map and mandatory reserved regions, stack/heap/static image budgets, loader/image format, clock/interrupt/UART availability, boot and debugger identity, simulator model fidelity, actual board and firmware identifiers, tests and logs. Do not invent memory addresses/pin mappings; use board manifests and approved vendor references.

Hardware acquisition is an independent schedule dependency. Begin with QEMU canonical profiles; Renode only for verified machine model, not a proxy for vendor FPGA/board. Verify reset/repeated boot, real console/timer and supported peripheral acquisition, memory/fault and negative tests. Report exact hardware revision and environmental conditions. Any absent board/device/tool is BLOCKED with owner and next action.

## 6. Robotics and drone developer pack

Use the [Robotics](industries/robotics.md), [Drone](industries/drone.md) and [Hardware Board](HARDWARE-BOARD-ROADMAP.md) roadmaps as upstream device/profile work, not duplicated SDK work packages. Align with ADR 018 and [native sensor acquisition/streaming guide](../dev/native-sensor-acquisition-streaming.md).

| Product tier | SDK target | Example acceptance workload |
|---|---|---|
| Compact controller | ARM32/RV32 static native, C/C++ bounded profile | sensor replay with rate/timeout/invalid data; actual safe bench logger only after hardware gate |
| Companion computer | ARM64/RV64 Full MMU/qualified Linux or native POSIX, x86_64 development simulation | typed telemetry/logging and visualization, ROS 2 C++/Python message exchange, capability denial and reconnect |
| Mixed native/companion | Separate capability-granted service transport | isolated diagnostics and bounded queues; overloaded GP companion does not cause unbounded RT resource consumption |

Library families (logical, reuse existing contracts, not new UAPI names): sensor/actuator clients; capability-gated bus/device access; time/deadline/cancellation, bounded pools; units/transforms and calibration metadata; versioned telemetry/logs and replay; device diagnostics; ROS 2 and micro-ROS adapter feasibility. Produce feature matrix, selected compiler/runtime and resource budget for each.

Demo progression: deterministic HOST trace replay → guest virtual sensor diagnostics → matched simulator or qualified board sensor logger → supervised inert bench fault tests → companion telemetry interoperability. Capture stale data, disconnect, timeout, revoked handles, missing device, malformed values, bounded queue overflow and cleanup. Separate physical hardware and simulated results. Do not claim hard real-time/delivery guarantees from averages, or assign a safety/certified/public deployment status. Real-world operational design and regulatory validation are outside this SDK plan.

## 7. Qualification protocol

### 7.1 CI and lab ladder

| Stage | When | Exact minimum proof |
|---|---|---|
| Static | Every touched SDK PR | repository docs/link/schema checks; public-header audit; deterministic fixtures; architecture and maturity check if available |
| Host | Each supported host/architecture | clean install, external consumer, compiler detection, relocation, negative mismatch, offline/tamper tests; CTest and sanitizers where applicable |
| Compile/link | Each declared target/compiler/runtime tuple | correct object format/ABI/attributes, exported symbols, authoritative target libs and map, no host contamination; debug/release; actual executable link |
| Guest | Canonical five-ISA integration plus each claimed additional tuple | outer runner checks OS boot AND independent installed test app output/exit; mismatch/denial/timeout tests; retain logs and commit/SDK identity |
| Semantic | Per enabled API and runtime | negative authority and lifetime, cross-profile unsupported cases, reference Linux/NDK/NT semantics where applicable; stress/fuzz; cross-core four-CPU gate as required by AGENTS.md |
| Simulation & physical | Board or robotics pack | verified simulator separately identified; hardware revision, actual boot/device tests, observed resource limits and fault/recovery; simulator does not satisfy physical badge |
| Release | Per pack candidate | exact artifact digest, SBOM/license/provenance, vulnerability triage, signature and offline install/rollback, reproducibility attempt, upgrade/ABI review |

Five canonical target YAMLs (one CPU) are the unchanged contract:
- [x86_64](../../delivery/targets/qemu/x86_64_desktop_headless.yaml), [ARM64](../../delivery/targets/qemu/arm64_desktop_headless.yaml), [RV64](../../delivery/targets/qemu/riscv64_desktop_headless.yaml) — Full MMU.
- [ARM32](../../delivery/targets/qemu/arm32_mmu_lite_headless.yaml), [RV32](../../delivery/targets/qemu/riscv32_mmu_lite_headless.yaml) — MMU-Lite.
- Additional [ARM32 MPU](../../delivery/targets/qemu/arm32_rtos_mpu_headless.yaml) and [RV32 MPU](../../delivery/targets/qemu/riscv32_rtos_mpu_headless.yaml) are required for claimed compact-profile rows, not substitutes for the canonical targets.
- Existing Linux candidate YAMLs and Android/Windows target definitions are composition inputs, not compatibility evidence. Select from the actual target tree; do not invent filenames.

Use the current [SDK guide](../dev/sdk_guide.md) for concrete flags. Example commands existing at the reviewed revision (run from repo root; tool availability varies):

```sh
./nirmaan doctor
cmake -S interface/sdk -B build/sdk -DBHARAT_SDK_BACKEND=HOST -DBHARAT_SDK_BUILD_TESTS=ON
cmake --build build/sdk
ctest --test-dir build/sdk --output-on-failure
cmake --install build/sdk --prefix "$PWD/bharat-sdk"
python3 tools/sdk/check_sdk.py audit-headers --repo-root . --json
python3 tools/lint/check_freestanding_deps.py --strict --baseline tools/lint/baselines/freestanding_deps.txt
python3 tools/lint/run_freestanding_fixtures.py --format text
python3 tools/sdk/build_sysroot.py --arch x86_64 --profile desktop --build-type Release --out-dir build/sysroot --dry-run
python3 tools/agents/verify.py --changed-files <changed-files>
python3 tools/abi/syscall_abi.py --check
python3 tools/check_implementation_maturity.py
python3 tools/run_qemu_matrix.py --headless --smoke --all-arch
./nirmaan verify --all-boards
```

On Windows use .\nirmaan.ps1 doctor and .\nirmaan.ps1 verify --all-boards; adapt python executable/path syntax per guide. Native compile, link and guest usage follow guide, not HOST CTest assumptions. If changing scheduler/IPC/uRPC/TLB/capability/CPU architecture paths, run the required SMP check with actual online CPU count: python3 tools/agents/verify.py --smp-smoke --changed-files <files>. For artifact audit, use the CLI and target-layer policy documented in the [freestanding dependency gate review](https://github.com/CloudCarpentry/Bharat-OS/blob/c9b20d31c98075fc44c61515925f4bb0ae01dc5b/docs/reviews/BH-BUILD-P0-009-freestanding-dependency-gate.md); pass real SDK application ELF/map or link-boundary manifest and retain tool output. These tools were merged on developer after the original SDK baseline. The SDK pipeline wraps existing gates, does not alter or replace them. Final exact SDK CLI/flag names from PROD-002/007 are still proposals.

### 7.2 Evidence data model (proposal for PROD-001)

Record one row per tuple plus one linked row per API/workload/test. Example structure, intentionally illustrative with null evidence; never publish this as a qualified target:

```yaml
schema_version: 1
row_kind: sdk_target
source_commit: null
sdk_release: null
host: {os: windows, arch: x86_64, environment: native}
target:
  arch: riscv32
  personality: native
  board_id: null
  board_revision: null
  memory_model: null
  exec_profile: null
  isa_extensions: null
  abi: null
  float_abi: null
  runtime: null
  capability_pack_hash: null
compiler: {family: gcc, version: null, digest: null}
linker: {family: null, version: null}
contract_hash: null
artifact_digest: null
maturity_ref: null
stages:
  source: NOT_RUN
  compile: NOT_RUN
  link: NOT_RUN
  install_consumer: NOT_RUN
  guest_run: NOT_RUN
  physical_run: NOT_RUN
evidence: []
blockers: []
```

Schema names to reconcile with existing manifests and actual repository vocabulary in 001. Required values must be non-null for a release row. Each executed test records command, tool version, date, target and observed CPUs (where relevant), source/build IDs, status, expected/observed outcome and artifact/log digest; attach immutable evidence. Test status PASS/FAIL/BLOCKED/SKIPPED/NOT_RUN is separate from authoritative implementation maturity. Gates relevant to a declared scope cannot be silently skipped. Explicit excluded features report a reason, not a passing test.

### 7.3 Measurable performance and reliability

Measure against paired baseline using matching architecture, CPU count, compiler config, memory backend, workload and emulator/hardware. Do not compare QEMU TCG to actual hardware as if equivalent. Keep raw samples and median, p95/p99, maximum observed latency and sample size; physical timing methodology and hardware clock documented.

| Measure | Proposed release decision |
|---|---|
| Supported rows/API cases | 100% relevant executed acceptance tests pass; declared scope explicitly lists unsupported rows/options |
| ABI safety | zero unexplained public ABI changes, symbol/header leakage or unsupported fake success |
| Developer workflow | clean fresh install and relocated external consumer pass on each claimed host; one documented diagnostic path for each failure family |
| Resources | actual text/data/BSS, stack high-water, heap, startup, idle/peak RAM and throughput against product budgets; approved per-board limits from manifest, no universal fabricated threshold |
| Runtime/real-time | record thread/IPC/timer latency, p99/worst observed jitter, queue backpressure, missed deadlines and CPU usage under specified workload; set numeric regression budget at first measured baseline, not a blanket guarantee |
| Release integrity | verified package hashes/signature, complete scoped SBOM and license review, no unresolved release-blocking vulnerabilities; reproducibility/rollback evidence |

## 8. Release lifecycle and risk register

Use SemVer for public SDK API; separately version native ABI, catalogue and runtime per contract; version lock pins exact compiler/runtime/source/SDK hashes. Rebuild third-party packs from reviewed sources with license obligations. Keep compatibility windows explicit: compatible SDK/OS pairs, deprecation warnings, documented migrations; an incompatible change requires version bump and updated tests, not silent loading. Proposed LTS target: two years after staffing, vulnerability response and support policy are approved. No guarantee without maintainers.

| Release | Minimum scope | Promotion condition |
|---|---|---|
| Preview 0.x | HOST tools, compile/link, evidence catalogue, explicitly limited native guest rows | G0/G1 and observed scope published; limitations conspicuous |
| Native Core 1.0 | qualified C/C++ rows and supported native service/POSIX subset | relevant G0–G3, G6; independent external guest execution |
| Embedded/India 1.x | board-specific static SDK and supported profiles | Native Core relevant subset plus G5 physical board; simulation-only variant labelled |
| POSIX/Linux 1.x | selected source APIs and pinned Linux libc/sysroot workloads | G4 reference/differential tests + release gates |
| Robotics 1.x | virtual diagnostic pack separately from physical pack | G3/G4 as relevant, G5 for physical claims; none asserts operational safety |
| Ecosystem packs 2.x candidates | Android, Windows, Python, Java, .NET independently | scoped G4 and G6 with actual guest/runtime evidence; no all-or-nothing requirement |

| Risk | Trigger | Mitigation / owner |
|---|---|---|
| Wrong ABI/runtime or host leakage | object/symbol mismatch, host paths, unexpected runtime import | fail early, pinned isolated sysroot, negative tests; SDK compiler lead |
| Dependency on unfinished authority | native/device/foreign API returns unsupported or stub | retain explicit error and create tracked BH-SC/owner dependency; service owner |
| Cross-agent collision | simultaneous SDK CMake, RV32 or service/ABI edits | file reservation and small independent PRs; maintainer |
| Unsupported architecture/runtime port | upstream runtime lacks exact target, JIT/protection gap | feasibility flag, alternative scoped interpreter or guest runtime; language owner |
| Board unavailable or vendor revision differs | no hardware/bitstream/revision/license | BLOCKED physical claim; manifest/spec audit only; platform owner |
| Third-party licensing or vulnerability | distribution rights absent, unresolved severe vulnerability | reference user-installed licensed tools, SBOM/license and security review; release owner |
| Delivery optimism | static or mock evidence used as runtime claim | maturity authority and required raw guest evidence; quality owner |
| Unbounded robotics resource/safety risk | missed deadline, disconnect, unauthorized output | safe diagnostic test scope, bounded data and physical independent review; device owner |

## 9. Reference index and normative use

Pin exact versions/revisions when creating implementation tasks. These are upstream source references for engineering, not certification or vendor endorsement. Existing board guide supplies the original publisher images and board-specific datasheets.

| Topic | Primary references | How to use |
|---|---|---|
| Project architecture, current SDK, test truth | [AGENTS](../../AGENTS.md), [SDK README](../../interface/sdk/README.md), [developer guide](../dev/sdk_guide.md), [maturity](../../interface/contracts/implementation_maturity.json), [ABI freeze](../dev/kernel-boundary-abi-freeze-plan.md) | enforce boundaries and existing commands; only actual evidence raises maturity |
| Cross compilation and ISA ABI | [GCC RISC-V options](https://gcc.gnu.org/onlinedocs/gcc/RISC-V-Options.html), [Clang cross-compilation](https://clang.llvm.org/docs/CrossCompilation.html), [CMake toolchains](https://cmake.org/cmake/help/latest/manual/cmake-toolchains.7.html), [RISC-V ELF psABI](https://github.com/riscv-non-isa/riscv-elf-psabi-doc), [Arm ABI](https://github.com/ARM-software/abi-aa) | pin compiler triple/ISA/calling conventions/target vs host search paths; probe ELF |
| POSIX/Linux | [POSIX Issue 8](https://pubs.opengroup.org/onlinepubs/9799919799/), [personality syscall roadmap](PERSONALITY-SYSCALL-ROADMAP.md) | define function/option semantics, not compliance certification; differential suite uses pinned reference Linux |
| Android | [Android NDK ABIs](https://developer.android.com/ndk/guides/abis), [Android vertical roadmap](industries/android.md) | choose supported ABI/API level; NDK before ART/APK |
| Microsoft toolchain/PE | [MSVC supported platforms](https://learn.microsoft.com/en-us/cpp/overview/supported-platforms-visual-cpp?view=msvc-170), [PE/COFF format](https://learn.microsoft.com/en-us/windows/win32/debug/pe-format) | distinguish host compiler and OS target; independent loader/import and runtime tests |
| Python | [CPython configure/cross-build](https://docs.python.org/3/using/configure.html), [MicroPython porting](https://docs.micropython.org/en/latest/develop/porting.html) | pin interpreter, extension and hosted vs compact runtime |
| Java and .NET | [OpenJDK build guide](https://github.com/openjdk/jdk/blob/master/doc/building.md), [.NET Native AOT](https://learn.microsoft.com/en-us/dotnet/core/deploying/native-aot/) | target runtime dependencies; interpreter/JIT/AOT separate; VM and FFI authority |
| Indian hardware | [SHAKTI SDK](https://shakti.org.in/shaktisdk.html), [GC2025 SoCs](https://shakti.org.in/gc2025-shakti.html), [C-DAC VEGA ARIES v3](https://www.vegaprocessors.in/ariesv3.php), [ARIES ALPHA](https://www.vegaprocessors.in/ariesalpha.php), [VEGA AS1061](https://www.vegaprocessors.in/vega-as1061.php), [illustrated board guide](../dev/indigenous_processor_sdk_guide.md) | acquire exact board/SoC/bitstream spec, use source photos/pinouts, separate IP from actual hardware, gate physical results |
| Robotics | [ROS REP-2000](https://www.ros.org/reps/rep-2000.html), [micro-ROS RTOS support](https://micro.ros.org/docs/overview/rtos/), [ADR 018](../adr/018-virtual-robotics-device-path.md) | pin distribution/middleware/transport, use native authorized clients, no upstream support assumption |
| Supply chain | [SPDX 2.3](https://spdx.github.io/spdx-spec/v2.3/), [SLSA provenance framework](https://slsa.dev/spec/v1.2/), [existing release tools](../../tools/verify/) | reuse release evidence, pinned source and manifest, no SLSA certification claim |

## 10. Implementation PR handoff checklist

For each proposed task: identify current developer commit, recent overlapping PRs, owner and only intended files; record actual paths and dependency IDs; list acceptance tests (commands, expected outputs, negative cases); declare excluded architectures/features; attach source/build/runtime/hardware evidence; report each gate with PASS/FAIL/BLOCKED/SKIPPED/NOT_RUN and reason; record architecture, security and freestanding/dependency safety per AGENTS.md. Never change unrelated kernel, scheduler, GUI, board or CPU code to make SDK tests green. Never merge a production claim without observed evidence.

**Immediate next PR recommendation: BH-SDK-PROD-001-A/B.** Deliver catalogue/schema and deterministic test fixtures first; estimate remaining work from actual gaps. Independent audit-only tasks 002-A and 004-A can start in parallel after reserving files. This planning document introduces no executable changes, new ABI, accepted ADR, compiler support, physical qualification or new release status.
