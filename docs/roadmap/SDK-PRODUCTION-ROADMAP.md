---
title: Bharat-OS Production SDK, Toolchain and Robotics Roadmap
status: Proposed
owner: SDK and Developer Experience Working Group (proposed)
last_updated: 2027-01-02
tags: [roadmap, sdk, toolchain, language-runtime, robotics, drone, indigenous-riscv]
---

# Bharat-OS Production SDK, Toolchain and Robotics Roadmap

**Implementation companion:** [SDK engineering execution plan](SDK-PRODUCTION-EXECUTION-PLAN.md) gives the detailed PR-sized deliverables for all 17 BH-SDK-PROD packages, target/toolchain contracts, proposed release layout, dependency schedule, first-sprint assignments, acceptance evidence, risks and upstream references. These are proposed tasks; this roadmap remains the milestone and gate baseline.

## 1. Mission and non-goals

Deliver one composable developer platform for Bharat-OS from small controllers to multicore desktops. A developer should be able to install a pinned SDK, select a board, personality and protection profile, build with an appropriate standard compiler, package, deploy, debug, test and profile an application without checking out the kernel. Support native applications first, then source-compatible POSIX, Linux binaries, Android applications and Windows applications through their respective compatibility layers. Build a dedicated robotics/drone developer pack on the same native interfaces.

Do not create a new kernel, new SDK per board, or a competing compiler or libc. Build on `interface/sdk/`, `core/lib/bharatlibc/`, authoritative UAPI/IDL, Nirmaan, existing toolchains and hardware capability packs. This plan is proposed delivery work; it neither changes existing ABI or maturity claims nor grants permission to alter kernel policies. Accepted ADRs and contracts take precedence. No claim of POSIX certification, universal Linux/Android/Windows binary compatibility, hard real-time guarantees or safety certification.

## 2. Baseline and gaps (developer branch, source review only)

| Existing foundation | Delivery gap |
|---|---|
| [SDK v0.1](../../interface/sdk/README.md), standalone CMake C project, HOST/NATIVE backends, relocatable `Bharat::sdk`, public header checks | Complete native guest integration, C++ support, compiler/runtime matrices and trustworthy external developer install |
| [Developer guide](../dev/sdk_guide.md), `bh-clang`, `tools/sdk/build_sysroot.py`, `tools/sdk/check_sdk.py`, artifact hash validation | Portable Windows host entry point, pinned offline toolchain packages, compiler ABI validation, sysroot variants, release CI |
| Native console/log/time/exit/system information and thread/HMEM surfaces | Native IPC, capability, device/sensor/actuator entries documented as unsupported; exercise real services without mocks; HMEM only where hardware/profile supports |
| BharatLibC and native thread runtime | Files, time of day, math, per-thread errno, TLS and POSIX conformance; reconcile differing TLS statements between SDK README and maturity inventory using guest tests |
| [Personality syscall roadmap](PERSONALITY-SYSCALL-ROADMAP.md) | Selected Linux libc, Bionic, Win32/NT and loader/runtime ports; track per-option semantics rather than headers alone |
| [Embedded boards/linkers](../architecture/embedded-board-support-framework.md), ARIES v3 manifest and hardware packs | Cross-compiler, linker, flash/debug, simulator and physical-board execution for each selected target |
| [ADR 018 virtual robotics path](../adr/018-virtual-robotics-device-path.md), sensor and actuator UAPI | Production authenticated IPC, physical device qualification, bounded time and resource evidence |

Authoritative [maturity inventory](../../interface/contracts/implementation_maturity.json) is unchanged. It lists Windows compatibility and native libc as PARTIAL. Windows PE image startup is explicitly unsupported in that inventory. SDK guide's documented verification environment lacked QEMU; compile or package evidence is not guest execution. This document does not independently execute repository tests or infer newer completion from historical reports.

## 3. Product architecture

![Proposed Bharat-OS production developer platform and SDK architecture](../assets/architecture/sdk-production-architecture.svg)

```text
IDE / CLI / CI (Windows, WSL, Linux; macOS later)
        |  Nirmaan + compiler drivers + dependency lock
        v
SDK catalogue / resolver: host, target ISA, board, personality, runtime,
                          memory model, execution profile, capabilities
        |
        +-- Native SDK (C ABI, C/C++ libraries, language bindings)
        +-- POSIX SDK (native source compatibility, documented subset)
        +-- Linux sysroot (Linux ABI / glibc or musl)
        +-- Android SDK/NDK integration (Bionic / Binder / ART)
        +-- Windows SDK integration (PE/COFF / NT / Win32)
        |
        +-- Embedded / robotics pack (native RT, optional companion)
        |
  package validation + authorized loader + deployment + debugging
        |
  stable UAPI / IDL -> native runtime or isolated personality adapter
        -> capability-gated services -> drivers / platform / HAL / kernel
```

Personality is independent of ISA, board, memory model, execution policy (GP/RT/MIX), device profile, and optional hardware pack. HOST means developer-machine execution only; do not conflate it with Windows/Linux target personality. NATIVE is a distinct ABI. Keep the current SDK CMake backend rules until a reviewed extension adds packaging for compatibility sysroots; do not relax the NATIVE personality check to fake compatibility.

### 3.1 Placement and owners

| Location | Responsibility |
|---|---|
| `interface/sdk/{include,core,native,compat,runtime-host,bindings,tools,examples}` | Public headers, package exports, convenience APIs, runtime integration contracts, language and workload examples; inventory real layout before adding paths |
| `interface/contracts/`, UAPI/IDL under `interface/` | ABI, operation IDs, wire types, manifest/feature definitions; generate language bindings from one authority |
| `core/lib/{bharatlibc,runtime,syscall}` | Authoritative freestanding runtime, libc, trap veneers; link approved targets, not borrowed kernel or hosted symbols |
| `core/personalities/` | Foreign ABI translation; distinct runtime and loader policy; no new personality logic in SDK wrapper or kernel |
| `core/services/`, `core/drivers/`, `core/stacks/` | Actual resource authority, hardware control, device/application protocols |
| `delivery/cmake/toolchains/`, `delivery/targets/`, `delivery/packs/`, `platform/boards/` | Toolchain selection, target composition, board identity, generated linker inputs; reuse existing resolver |
| `tools/sdk/`, `tools/board/`, `tools/nirmaan/` | Host-side SDK build/install/check, board tools, CLI integration |
| `quality/`, `docs/dev/`, `docs/roadmap/` | Qualification, developer guide, scope and evidence |

Use a stable C ABI as cross-language boundary; fixed-width wire structures, version, size, alignment assertions and opaque handles; explicit ownership and destruction, cancellation, deadlines, error translation, rights and revocation. Pointer-sized values permitted for process-local FFI only, never passed over wire. Bindings may not manufacture capability handles or access kernel-private headers. Keep privileged work in existing authority adapters. Add ADRs and update contract registry before any new public ABI, service, profile policy or changed validation requirement.

### 3.2 Packaging and developer experience

Proposed SDK catalogue identity: SDK release + host OS/arch + target ISA/ABI/endianness + personality + board/profile + protection model + execution policy + libc/runtime variant + compiler/version + ABI hash + required capability-pack features. Record target triple, ISA extensions, float ABI, linker model, loader format, CRT, archive/object hashes, dependency sources/licenses, runtime and minimum compatible OS ABI. Refuse incompatible target, floating ABI, runtime, library, version or feature combinations before linking. Keep a distinct isolated sysroot and pkg-config/CMake paths per variant; no automatic fallback to HOST or to another libc.

Release distribution: relocatable tar/zip packages, signed manifest + checksums, SBOM (SPDX/CycloneDX), dependency lock, pinned tools/runtime versions, source/rebuild recipe and license notices; support offline cache and offline verification, revocation/rollback policy, versioned SDK API/ABI and compatibility matrix. Use OSS toolchains under their licenses; MSVC, vendor SDKs and proprietary redistributables are user-supplied/licensed or distributed only with verified rights.

Provide CMake presets, Ninja, Make, Meson cross files, pkg-config, VS Code tasks/launch, Visual Studio CMake integration, MSBuild for Windows applications, Gradle/Maven, dotnet/NuGet, Python wheels and virtual environments where applicable. Support a documented self-hosted build only after guest filesystem/process/network/toolchain prerequisites are proven; host cross-build is the initial production workflow.

Proposed CLI UX (NOT currently implemented commands; names and flags to be reconciled with Nirmaan):
```sh
nirmaan sdk list
nirmaan sdk install --target <catalogue-id>
nirmaan sdk doctor --target <catalogue-id>
nirmaan sdk init --template native-cpp
nirmaan sdk build --target <catalogue-id>
nirmaan sdk run --target <catalogue-id>
nirmaan sdk debug --target <catalogue-id>
nirmaan sdk package --target <catalogue-id>
```
Use existing sysroot and check tools underneath. Choose target via catalogue, not generated preset guesses. Ship GDB/LLDB remote debug and symbols, map/symbol/ELF or PE inspection, stack traces, optional OpenOCD/vendor probe integrations, QEMU/Renode; retain unstripped symbols separately and redact secrets from logs.

## 4. Compiler and language support matrix (target plan, not current support)

| Tool/language | Native / POSIX | Linux personality | Android personality | Windows personality |
|---|---|---|---|---|
| GCC / G++ | P0 C, P1 C++ on five ISAs, board-specific freestanding variants | Standard Linux cross GCC, separate glibc/musl sysroot | Not baseline for current NDK; use NDK Clang | MinGW-w64 GCC C/C++ for matching PE ABI after loader/runtime |
| Clang / Clang++ / LLD | P0 C, P1 C++ ELF using explicit target; existing wrapper | Linux-target Clang + matching libc/toolchain | Official NDK Clang/Bionic | clang-cl + appropriate PE linker and runtime |
| VCC / VC++ (interpreted as Microsoft Visual C/C++ / MSVC, cl.exe) | Windows host IDE/debug tools and portable hosted tests; native ELF produced by GCC/Clang, not cl.exe | Visual Studio remote/WSL cross-build with GCC/Clang | Visual Studio/Gradle tooling invokes NDK; not cl.exe target | x64 first, ARM64 next subject to vendor tools and guest PE ABI; no RISC-V MSVC promise |
| Java | OpenJDK port via native POSIX/runtime substrate; interpreter first, JNI, JIT later | Pinned OpenJDK on proven Linux ABI | javac/Kotlin/Gradle + DEX/ART; APK lifecycle and services | Selected Java Windows runtime only after supported Win32 semantics |
| C# / .NET | C# host build and managed native port (runtime/Mono or NativeAOT feasibility per arch); P/Invoke stable C ABI | Pinned .NET runtime first where official ISA/libc supported | .NET Android managed app on validated ART/JNI/UI stack | .NET console/service workload after PE/Win32 runtime; GUI frameworks later |
| Python | CPython on Full MMU with POSIX/extension ABI; MicroPython constrained build for MCU | CPython binary and supported wheels against selected libc/ISA | Explicit embedded interpreter/app binding; no generic Android system Python | Pinned Windows CPython and extension modules after required Win32 APIs |

C++ progression: freestanding subset (constructors, destructors, new/delete, static initialization, type traits) -> hosted STL containers/strings/algorithms -> TLS, threads, exceptions/unwind, RTTI, shared libraries only when backed by tested runtime. Choose one libstdc++ or libc++/compiler-rt/libgcc combination per build; no cross-toolchain C++ ABI guarantee; cross-library public ABI is C. MCU RT builds have configurable no-exception/no-RTTI/no-heap-after-init options, no silent fallback.

Managed runtime portability is a separate product: native managed execution requires allocation, clocks, files, networking, threading/TLS, GC safepoints and signal/fault behavior; JIT additionally needs W^X transitions under authorized VM policy, instruction-cache synchronization and architecture context support. AOT reduces JIT needs but does not eliminate runtime/GC/OS dependencies. Maintain package ecosystem versions and native extension compatibility; do not claim existing support from compiling bytecode on a host. Keep JVM/.NET/CPython off hard real-time control loops; MicroPython only for bounded, non-critical scripts. Start runtime ports on x86_64/ARM64 Full MMU, RV64 after upstream/custom-port feasibility and evidence.

## 5. Architecture, memory and personality scope

| Architecture/target | Native C/C++ | POSIX | Linux | Android | Windows |
|---|---|---|---|---|---|
| x86_64 Full MMU | First production candidate | Full selected profile | glibc/musl static then dynamic | x86_64 NDK, then ART | x64 PE first |
| ARM64 Full MMU | First production candidate | Full selected profile | glibc/musl static then dynamic | arm64-v8a NDK, then ART | ARM64 PE after x64 |
| RV64 Full MMU | Early production candidate | Selected profile | Static then dynamic | Research only, not a standard production NDK promise | Not planned unless a supported runtime/toolchain/ABI exists |
| ARM32 MMU-Lite | Native compact | Bounded source subset | Selected Linux ABI feasibility, not full compatibility by default | Later armeabi-v7a only on suitable Full MMU/guest support | No initial target |
| RV32 MMU-Lite | Native compact | Bounded source subset | Research per BH-SC-ABI-017, not assumed | Excluded initially | Excluded initially |
| ARM32 MPU / RV32 PMP | Static constrained, board-specific | No fork/demand paging; bounded RT subset | Excluded | Excluded | Excluded |

Extend MMU-Lite to other architectures only where runtime properties and target definitions permit. POSIX here means source compatibility layered on BharatLibC/native services, not new raw syscall ABI or certified POSIX. Linux compatibility is same-ISA Linux ELF with pinned UAPI, dynamic-linker and libc semantics, not Linux emulation across ISA. Android NDK execution is distinct from APK support; Windows NT ABI is distinct from Win32 and PE loader. Existing compatibility roadmap owns kernel and service dependencies:
- BH-SC-NATIVE-003 (native authority); BH-SC-FS-004 and POSIX-005 for filesystem and TLS; BH-SC-LINUX-006/007 plus NET-008 and TERM-009 for Linux applications.
- BH-SC-ANDROID-010, BINDER-011 and ART-014 for Android.
- BH-SC-WIN-012/013/015 for PE and userspace Win32; qualify named SDK/runtime/API versions.
- BH-SC-ABI-017 and QUAL-018 for ISA feasibility, semantic coverage, differential tests.

## 6. Indigenous processor SDK & BSP enablement

![Indigenous processor SDK qualification roadmap](../assets/architecture/indigenous-sdk-qualification.svg)

See the [illustrated indigenous processor SDK and board qualification guide](../dev/indigenous_processor_sdk_guide.md) for official ARIES photographs and pinout, SHAKTI Yamuna/Ganga FPGA board and core references, ARIES ALPHA connectivity board, VEGA AS1061 CPU IP diagram, vendor documentation, and board-by-board delivery gates.

Use the same RISC-V GCC/LLVM toolchain families, board manifests and generated linkers; avoid separate OS/SDK forks. One board qualification record per concrete revision, not a generic claim that all cores in a family work.

| Priority | Candidate | Intended path |
|---|---|---|
| India 1 | C-DAC ARIES v3.0 / THEJAS32 / VEGA ET1031 | Existing board manifest shows RV32IM_Zicsr, soft ABI, SRAM-resident boot, 250 KiB application/kernel SRAM window and reserved BootROM region. Select ILP32 only after compiler attribute check. Validate PMP availability; never advertise enforced isolation on a board that lacks it. Tiny static SDK, UART/sensor demo, Renode only with a verified matching model, then physical board. |
| India 2 | IIT Madras SHAKTI Yamuna (32-bit) and Ganga (64-bit) documented FPGA SoCs | Import reviewed vendor board specifications and ISA/privilege configs; use RV32/RV64 backend as supported, FPGA deployment and debug, qualification of timer/interrupt/UART, protection and memory layout. |
| India 3 | C-DAC ARIES ALPHA v1.0, other SHAKTI E/C-class SoCs and C-DAC VEGA 32-bit/64-bit IP including AS1061 | After ARIES v3 baseline, evaluate ALPHA's classic CAN/Ethernet/microSD connectivity via its own board profile. Establish exact development board/SoC revision, availability, BSP license, debug and protection model for other cores; a CPU IP core is not an available complete board. |
| India 4 | Future DIR-V and other Indian processors, including non-RISC-V | Discovery/feasibility register with ISA, toolchain license and board documentation; a new ISA requires separate architecture decision and port, never a RISC-V alias. |

Board pack must expose compiler `-march/-mabi` (or equivalent), CPU feature/ELF attribute checks, floating ABI, stack/heap/static RAM budgets, board memory regions, timer/interrupt/UART, boot privilege, boot media, linker generator integration, validated firmware image format, debugger/flash adapter and device descriptions (DTS or existing board schema). Verify actual target identity and refuse unsupported firmware images. No hardcoded invented memory or peripheral locations; use existing manifest, hardware discovery and vendor reference.

Board release ladder: documentation reviewed -> compiler/ELF link -> static memory/protection validation -> verified simulator (or BLOCKED) -> physical boot -> real peripheral and interrupt tests -> endurance/power-cycle/capability enforcement where supported. Track hardware availability and HIL lab evidence separately. Use vendor SDK/firmware and PlatformIO adapters when license and contracts allow, not a replacement for Bharat-OS runtime. If no PMP/MPU, explicitly restricted trusted RT profile only after separate architectural/security review.

## 7. Robotics & drone SDK pack (civilian research, inspection, education and industrial robotics)

Reuse [hardware capability packs](../architecture/hardware-capability-packs.md) and accepted ADR 018. One board-independent public library/API, with HOST simulator, NATIVE authenticated service clients and optional Linux/POSIX portable integration. Do not duplicate sensor/actuator protocol, grant raw MMIO by default, or place robot policy in kernel.

| Library/module (proposed logical components) | Function and constraints |
|---|---|
| Device services clients | `bharat_sensor`, `bharat_actuator` equivalents consume existing versioned sensor/actuator UAPI; capability-scoped acquisition and stream lifecycle, unit/timestamp metadata, bounded read/queue and explicit unsupported errors |
| Bus and device SDK | I2C/SPI/UART/CAN/CAN-FD/PWM/GPIO as capability-gated drivers/services with discoverable options; no direct physical-address or unrestricted access |
| RT utilities | Monotonic timestamps, periodic tasks, deadlines and cancellation, fixed-size memory pools, bounded queues; verify scheduling/timer assumptions on physical hardware, no fabricated priority inheritance |
| Robotics math | Units, coordinate frames, transformations, calibration log formats and reusable numerical helpers with fixed-point/float variants contingent on CPU features; deterministic test data |
| Telemetry/logging | Typed and versioned sensor messages, bounded logging and replay, drop/backpressure counters, authenticated device communications; keep reporting separate from any real-time critical path |
| Simulation/diagnostics | Reuse generic virtual device path, QEMU and verified Renode models, recorded sensor fixtures, visualization, host-side SIL and HIL adapters |
| Ecosystem | ROS 2 bridge on qualified Full MMU Linux/native POSIX runtime; micro-ROS transport/RTOS adapter feasibility on constrained boards, pinned middleware and license; ROS 2 desktop SDK for C++/Python companion applications |

Profiles:
- Tiny controller: RV32/ARM32 static C/C++ with fixed memory budget; limited sensor and abstract actuator diagnostics on a bench fixture. No JVM or full ROS 2.
- Robot/drone companion: ARM64/RV64 Full MMU (x86_64 simulation) with C++/Python ROS 2 adapters, telemetry, data logging and non-critical compute.
- Integrated platform: explicit capability-granted communication between a bounded native RT controller and a GP companion. No dependency from RT path on garbage collection, network availability or UI. HMEM or accelerators optional only after supported authority paths and ownership tests.
- Demo sequence: (1) HOST sensor replay, (2) QEMU virtual robot read/diagnostic dashboard, (3) qualified Renode or physical board sensor logger, (4) supervised bench test with safe inert fixture, (5) companion telemetry interoperability. No autonomous flight or public deployment claim; actual operating safety, regulatory and hardware requirements require independent specialist validation.

Safety and failure evidence: explicit invalid/revoked authority denial, stale stream and replay rejection, bounded queues and resource exhaustion, missing device, disconnect, watchdog/fault/timeout, restart/recovery and fail-safe output behavior on an inert test fixture. Record worst observed latency/jitter, sample loss, stack high-water, memory and CPU load, with hardware clock methodology and test conditions. A simulation result cannot establish flight safety, actual hard real-time guarantees or physical device qualification.

## 8. Dependency-driven execution roadmap

![Indicative production SDK delivery windows and independent Native Core release](../assets/architecture/sdk-production-delivery-roadmap.svg)

All IDs below are newly proposed planning IDs under BH-SDK-PROD, not existing GitHub issues. Reconcile with open PRs, BH-SDK-006 series and current agent owners. Time windows assume multiple independent owners and start at program approval; they are illustrative, not schedule commitments. Delivery is gate-driven.

| Wave / estimated window | Work packages | Acceptance (all start PLANNED) |
|---|---|---|
| P0-A / weeks 1–3 | PROD-001 SDK inventory + coverage catalogue; PROD-002 host CLI/portable compiler driver and toolchain lock | machine-readable target matrix, concrete paths, no unsupported claims; HOST/NATIVE mismatch negatives, Windows/WSL/Linux clean-host install, GCC/Clang identification |
| P0-B / weeks 3–8 | PROD-003 native C sysroot + CRT/linker closure; PROD-004 independent guest app harness | five canonical ISA builds with GCC and Clang where toolchains exist; external installed consumer loads and exits under actual guest; MMU-Lite and MPU cases; report BLOCKED accurately |
| P0-C / weeks 5–10 | PROD-005 native capability/service API closure and native libc/POSIX minimum contracts, coordinated with BH-SC | host and guest positive/negative effective authority tests; no stubs marked operational; filesystem, IPC, TLS/errno and time behavior where supported |
| P1-A / weeks 8–16 | PROD-006 C++ runtime; PROD-007 release packaging/versioning/IDE | constructors and freestanding C++ run in guest; hosted C++ feature subsets mapped; reproducible SDK archive, signature/SBOM, relocatable external CMake consumption |
| P1-B / weeks 10–20 | PROD-008 Linux/POSIX SDK matrix; PROD-009 indigenous board pack/export | selected glibc/musl workload differential tests; ARIES then SHAKTI board qualification records, physical evidence before hardware-supported badge |
| P1-C / weeks 10–22 | PROD-010 robotics clients and safe simulator demos; PROD-011 companion ROS 2 / micro-ROS feasibility | reuse ADR 018, tests demonstrate real authorized device path, negative cases and bounded resource use; companion message interoperability and separately reported hardware evidence |
| P2-A / months 5–9 | PROD-012 Android NDK and ART SDK; PROD-013 Windows SDK toolchain/runtime | actual Bionic executable then selected APK; actual MinGW/clang-cl/MSVC x64 PE workload then ARM64 where supported; malformed image and permission failures |
| P2-B / months 6–12+ | PROD-014 Python; PROD-015 Java; PROD-016 C#/.NET; PROD-017 LTS release & broader validation | named interpreters/runtime binaries execute representative language workloads and authorized FFI; extension/package subset; independent installer, ABI upgrade checks, support and maintenance policy |

Dependency notes: 001 -> 002/003/009 audit; 003 -> 004 -> 006; 005 and relevant BH-SC contracts gate 008/010/012/013/014–016. 007 can design packaging early but release only with verified dependencies. 009 and 010 can start with board manifest/host-only design in parallel, not physical control until qualified. 011 depends on verified transports. Managed languages first target Linux personality on qualified Full MMU to reduce port risk; native runtime port follows. No dependency on completing full Java/.NET/Windows support before shipping a qualified native C/C++ SDK.

### 8.1 Agent-ready work package definitions

| ID (prefix BH-SDK-PROD-) | Initial owned scope | Deliverable / gate |
|---|---|---|
| 001 | SDK/tooling/docs/test inventory only | JSON schema and generated report keyed by full target tuple; detects missing evidence, conflicts, unsupported combinations; baseline test fixtures; no public ABI changes |
| 002 | `tools/sdk/`, SDK bin entrypoints, delivery toolchain discovery | Windows PowerShell/cmd and Linux/WSL consistent entry points, pinned version/hash, no PATH leakage; resolve existing CMake toolchains, no fabricated defaults |
| 003 | SDK CMake/sysroot and authoritative existing runtime linkage | GCC/Clang C ABI probe for each ISA including soft-float and runtime helpers; static link, maps, no host imports; report per target |
| 004 | `quality/`, SDK examples and guest harness | external installed SDK app packaged and run by existing launcher; guest asserts expected output and exit; malformed/mismatched binaries rejected |
| 005 | native wrappers, reviewed existing authority adapters | capability/IPC/files/thread/TLS/errno contracts and negative tests; request separate kernel/service issues for missing prerequisites |
| 006 | C++ SDK/runtime integration | C++ freestanding and hosted profiles, library selection and ABI/FFI checks; exceptions/RTTI only where supported |
| 007 | release/packaging/IDE | signed manifests, SBOM, offline install, compatibility checks, clean-host CI, developer quickstarts |
| 008 | compatibility SDK and tests | POSIX feature inventory and per-libc Linux sysroots, differential workloads against Linux |
| 009 | board packaging/configuration, board-owner coordination | ARIES and SHAKTI board packs, size/link/flash/debug validation, hardware status |
| 010 | native device client libs and sample apps | ADR 018-compatible clients, simulator and authorized runtime proof; safe fixture only |
| 011 | SDK robotics integration adapters | ROS 2 and micro-ROS pinned feasibility, transport interoperability, timing and memory reports |
| 012 | Android SDK integrations | NDK/Gradle setup, API-level capability matrix, Bionic then actual APK proof |
| 013 | Windows SDK integrations | MSVC/clang-cl/MinGW PE compatibility matrix, supported NT/Win32 symbols/runtime imports, licensed dependency path |
| 014 | Python runtime/bindings | CPython C extension and supported wheel ABI; MicroPython constrained interpreter feasibility |
| 015 | Java runtime/bindings | OpenJDK interpreter/JNI and GC/thread behavior first, Java packages and later JIT evaluation |
| 016 | C# runtime/bindings | .NET/Mono/NativeAOT feasibility, P/Invoke, managed exception/GC/thread behavior, NuGet compatibility |
| 017 | release qualification | regression coverage, migration policy, documentation, vulnerabilities, release artifacts and release train |

Initial parallel assignment recommendation: Agent 1 = PROD-001; Agent 2 = PROD-002 audit/implementation in separate files only after schema agreed; Agent 3 = PROD-004 harness design and existing guest evidence audit; Agent 4 = PROD-009 board SDK metadata audit or PROD-010 HOST fixtures (choose one). Before assigning, check open work, route using repo skills and reserve file ownership; no concurrent modifications to shared SDK CMake/sysroot contract, ARIES/RV32 platform, scheduling, VM, syscall/ABI, libc or GUI while relevant owners are active. No code task may silently replace existing authoritative libraries.

## 9. Qualification and release policy

Maintain per tuple and per API/function: source evidence, build/link/package status, execution status (HOST only, QEMU, Renode, physical), actual compiler/runtime/OS build IDs, capabilities, tests, stdout/exit, observed hardware, known gaps. Use repository maturity enum separately; statuses PASS/FAIL/BLOCKED/SKIPPED/NOT RUN do not upgrade source maturity without evidence. Catalogue generated from authoritative contracts and measured results, not manually curated marketing.

| Gate | Required checks |
|---|---|
| G0 bootstrap | Fresh Linux/WSL/Windows hosts install/verify SDK and offline cache, select catalogue ID, build standalone external project; no repo-private headers or host include leakage |
| G1 binary correctness | GCC + Clang where available, C/C++ language/profile test suite, ELF/PE headers/attributes, link maps, compiler builtins, alignment, struct layout, relocations, exported symbol/ABI diffs; wrong architecture/ABI/sysroot rejected |
| G2 execution | Canonical 5-ISA QEMU smoke, additional ARM32/RV32 MPU and other claimed tuples, actual external target test app loaded from signed or policy-validated package; four-CPU gate where shared primitives affected |
| G3 semantic/security | Capability denial, malformed inputs, handle revocation, quotas, cleanup, cancellation, TLS, threads, files, sockets; ABI and differential suites, fuzzing, ASan/UBSan host, unsupported fail closed |
| G4 ecosystems | Actual guest C++/Linux/POSIX/Android/Windows and managed language workload per supported tuple, runtime/loader versions pinned; no claim from host compilation alone |
| G5 embedded/robotics | Board linker/memory budget, actual physical boot and peripherals, fault-injection and endurance on test fixtures, timing measurements, reset/rollback/debug; simulator coverage labeled separately |
| G6 release quality | Two clean build environments demonstrate reproducibility or document nondeterministic inputs; signed artifacts, SBOM/licenses, published ABI compatibility promises, install/upgrade/rollback tests, release notes, support policy |

Initial releases:
- 0.x developer preview: source/build checks and limited guest evidence; unsupported explicitly listed.
- 1.0 Native Core: only G0–G3 and G6 passed tuples for C/C++ core; selected POSIX APIs with measured subset. Separate Embedded/India and Robotics packs may remain preview.
- 1.x Embedded/Robotics and POSIX/Linux packs: each released independently when relevant G4/G5 meet hardware and software scope.
- 2.x candidate compatibility ecosystems: Android, Windows, Java, C#, Python packs promoted independently only against named scopes; LTS policy proposed (two-year maintenance target after staffing and security support review).

Proposed metrics: 100% of declared supported tuple/API tests executed and passing for the release; zero unintended ABI drift, host contamination, unsupported fake success or unresolved critical vulnerabilities. Track binary size, startup, peak RAM, CPU, p50/p95/p99 latency and worst observed jitter with workload/board/compiler/configuration and raw evidence; compare native apps to relevant same-hardware baselines, no universal performance target or hard RT assertion without controlled measurement.

Existing commands to be run by implementers (from repository root; verify available toolchain/emulator first):
```sh
python3 tools/agents/context_pack.py --area <actual-area> --format compact
python3 tools/agents/verify.py --changed-files <changed-files>
python3 tools/abi/syscall_abi.py --check
python3 tools/sdk/check_sdk.py audit-headers --repo-root . --json
python3 tools/check_implementation_maturity.py
python3 tools/run_qemu_matrix.py --headless --smoke --all-arch
./nirmaan doctor
./nirmaan verify --all-boards
```
Use documented `tools/sdk/build_sysroot.py` commands and the existing standalone CMake test/install workflow in [SDK guide](../dev/sdk_guide.md); apply repository SMP gate where appropriate. For roadmap-only changes no executable behavior is altered. Do not modify maturity JSON until actual implementation evidence passes.

## 10. First sprint: immediate recommendation

See [first-sprint assignments and implementation handoff](SDK-PRODUCTION-EXECUTION-PLAN.md#41-first-sprint-small-prs-for-currently-active-agents) for PR-sized owner boundaries and acceptance expectations.

Start BH-SDK-PROD-001 (P0, 1–3 engineering days estimated). Inventory SDK headers/symbols and real installed targets, existing presets, board catalogue, compiler/host combinations, ABI/personality support and existing test markers. Design a versioned evidence schema; explicitly separate source, compilation, linking, installed consumer, guest and physical evidence. Mark each gap and map it to BH-SDK-PROD or BH-SC dependency; add deterministic fixture tests, check invalid combinations, missing evidence, and HOST/NATIVE cross-contamination. Output reproducible JSON/Markdown under build artifacts; only schema/generator/docs/tests committed. Do not change kernel, APIs, linker contracts, boards or live runtime. Provide implementation tasks for the next sprint based on evidence, not estimates of readiness.

## 11. External reference points (verify exact versions during each port)

- [IIT Madras SHAKTI SDK](https://shakti.org.in/shaktisdk.html), [getting started](https://shakti.org.in/getting_started.html), [Yamuna and Ganga SoCs](https://shakti.org.in/gc2025-shakti.html).
- [C-DAC ARIES v3.0](https://cdac.gov.in/index.aspx?id=product_details&productId=ARIESv3.0), [VEGA AS1061](https://www.cdac.gov.in/index.aspx?id=product_details&productId=VEGAAS1061), [VEGA processor programme](https://vegaprocessors.in/).
- [Microsoft Visual C++ supported targets](https://learn.microsoft.com/en-us/cpp/overview/supported-platforms-visual-cpp?view=msvc-170) — not a generic ELF/RISC-V target compiler.
- [Android NDK ABI documentation](https://developer.android.com/ndk/guides/abis) — pin the supported ABI and API level, do not assume RISC-V production NDK capability.
- [ROS 2 on microcontrollers](https://micro.vulcanexus.org/), [supported RTOSes](https://micro.vulcanexus.org/docs/overview/rtos/) — Bharat-OS integration requires a validated port, not implied upstream support.

