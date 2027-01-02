---
title: BH-BUILD-P0-009 — Freestanding Dependency and Native Linkage Regression Gate
status: Implemented
owner: Build and Verification Working Group
last_updated: 2027-01-02
tags:
  - docs
  - reviews
  - build
  - freestanding
see_also:
  - automotive_build_hygiene_followups.md
---

# BH-BUILD-P0-009 — Freestanding Dependency and Native Linkage Regression Gate

## 1. Summary

This gate enforces section 5 of `AGENTS.md`: freestanding C rules, string and
memory library ownership, and cross-architecture build safety. It extends the
existing linters and does not duplicate the layer-reference checker.

The implementation has three parts:

1. **Static dependency and ownership checker** —
   `tools/lint/check_freestanding_deps.py`
   - Context-aware hosted/POSIX header checks using the machine-readable policy
     `tools/lint/policies/freestanding_runtime_ownership.json`.
   - Unauthorized kernel-private include detection, including relative paths.
   - Header-resolution auditing from `compile_commands.json`, compiler
     dependency files (`.d`), preprocessor include traces (`-H`), and the CMake
     File API.
   - Runtime ownership checks: duplicate generic `string.c`/`string.h` files,
     unapproved critical definitions, weak fallbacks, manual `extern`
     declarations, and direct CMake compilation of shared string sources.
   - Deterministic baseline handling with malformed and stale entry detection.
   - Changed-file filtering and text/JSON reports.

2. **Native artifact and symbol auditor** —
   `tools/lint/audit_native_artifacts.py`
   - Consumes `.o`, `.a`, ELF executables, linker maps and JSON manifests.
   - Uses `nm`/`readelf` or `llvm-nm`/`llvm-readelf`.
   - Evaluates dependency closure only at a real link boundary. Loose objects
     and archives report an inventory and unresolved symbols as evidence.
   - Detects missing runtime symbols, illegal hosted libc dependencies,
     duplicate strong definitions in one link, unexpected weak fallbacks,
     kernel-private runtime objects in non-kernel links, architecture mismatch,
     and missing compiler runtime helpers (`__aeabi_*`, 64-bit division helpers
     on 32-bit targets).
   - Weak undefined symbols are optional hook references: they are recorded in
     the boundary report and do not fail link closure. Weak definitions of
     runtime ownership symbols still fail unless they come from the approved
     runtime adapter; weak architecture compiler helper definitions are
     allowed because the kernel ELF does not retain their source path.
   - Linker-script probe symbols declared in the policy (`BH_KERNEL_LOAD_BASE`)
     can remain as undefined symbol-table entries after `DEFINED()` evaluation;
     they are reported but do not fail link closure.
   - Missing artifacts or missing tools return `BLOCKED` (exit 2), never an
     unconditional native-link `PASS`.

3. **Real compile/link fixtures and tests** —
   `tools/lint/fixtures/freestanding/`,
   `tools/lint/run_freestanding_fixtures.py`, and
   `tools/lint/tests/test_check_freestanding_deps.py`,
   `tools/lint/tests/test_audit_native_artifacts.py`,
   `tools/lint/tests/test_freestanding_fixtures.py`.
   - All fixtures use `-ffreestanding -fno-builtin -Wall -Wextra
     -Werror=implicit-function-declaration` and freestanding links use
     `-nostdlib -nodefaultlibs`.
   - 32-bit fixtures compile with `-m32` when multilib is available. Missing
     multilib is reported as `SKIPPED` with the compiler error.

## 2. Context policy

The policy distinguishes kernel, arch, hal, platform, drivers, services,
stacks, portable libraries, native SDK, applications, compatibility
personalities, hosted tests, host tools, and authorized third-party code.

- Compiler freestanding headers (`stddef.h`, `stdint.h`, `stdbool.h`,
  `stdarg.h`, `limits.h`, `float.h`, `iso646.h`, `stdalign.h`, `stdatomic.h`,
  `stdnoreturn.h`) are always allowed.
- BharatLibC standard headers in `core/lib/bharatlibc/include/standard/`
  (`assert.h`, `ctype.h`, `errno.h`, `inttypes.h`, `stdio.h`, `stdlib.h`,
  `string.h`, `sys/types.h`, `time.h`, `unistd.h`) are approved for hosted
  native layers (services, stacks, portable libraries, native SDK,
  applications) and rejected in kernel/arch/hal/platform/drivers.
- Hosted-only or POSIX headers that Bharat-OS does not provide
  (for example `pthread.h`, `signal.h`, `sys/mman.h`, `math.h`) are rejected in
  production native layers and allowed only in compatibility, hosted tests,
  host tools, and authorized third-party code.
- Link-layer headers (`kernel-private` includes such as `lib/base/string.h`)
  are authorized only for kernel-side layers and drivers.
- Narrow path overrides cover known hosted-only adapters and examples
  (`core/lib/bharatlibc/src/backends/host/`, `core/services/core/linux_hello/`,
  `core/stacks/modbus/host/`, `core/stacks/modbus/examples/`,
  `core/stacks/mqtt/examples/`, `quality/benchmarks/`, and `*_host.c`).

## 3. Current repository baseline assessment

`python3 tools/lint/check_freestanding_deps.py --no-baseline` on this branch
reports **66 pre-existing findings** in 3,125 scanned code/header files.
They are recorded individually in
`tools/lint/baselines/freestanding_deps.txt`:

| Category | Count | Explanation |
|---|---:|---|
| `kernel-private-include` | 38 | Existing services, stacks and compatibility code include `lib/base/string.h` instead of a native runtime header. These are genuine pre-existing layer leaks (services 8, stacks 14, compatibility 15, portable libraries 1) and are not permitted for new code. |
| `hosted-header` | 12 | Existing drivers and stacks use hosted `<string.h>`/`<stdlib.h>`/`<math.h>` includes in freestanding/native layers (drivers 9, stacks 2, services 1). They are pre-existing build-hygiene debt. |
| `manual-extern-declaration` | 16 | Existing manual `memcpy`/`memset`/`memmove`/`memcmp` declarations in kernel, arch, services, stacks, portable libraries and UI code. |
| **Total** | **66** | |

Notes:

- Permitted architecture-specific backends (`core/arch/**/memops*.c`) are
  accepted by policy and are not in the baseline.
- The approved authoritative implementations (`core/kernel/src/lib/base/string.c`,
  `core/lib/string/string.c`, `core/lib/bharatlibc/src/core/{memory,string}.c`,
  `core/lib/runtime/src/freestanding_string.c`, and the hosted test stub) are
  accepted by policy and are not in the baseline.
- The baseline uses individual keys (`rule|file|line|context|include`), not
  directory exclusions. Stale entries are always reported; they do not fail
  `--strict` by default so unrelated development-tree changes do not break
  the gate. Use `--fail-on-stale-baseline` to enforce stale-entry removal.
- No I2C implementation or tests were modified; the pre-existing
  `quality/tests/host/drivers/test_i2c_registry.c` include-path issue remains
  for the separate I2C work.

## 4. Compile/link regression fixtures

`tools/lint/run_freestanding_fixtures.py` runs twelve fixtures:

1. Valid freestanding compilation.
2. Valid link with approved runtime implementations.
3. Accidental host libc header dependency.
4. Unauthorized kernel-private include.
5. Missing `memcpy` implementation at a link boundary.
6. Duplicate strong `memset` definitions.
7. Unauthorized weak fallback.
8. Header shadowing from include-directory ordering (real `-H` trace and
   `compile_commands.json`).
9. Hosted-only executable passes while the freestanding link fails and the
   artifact audit reports the missing symbol.
10. Missing compiler-generated 64-bit division helper on 32-bit (`-m32`).
11. Legitimate architecture-specific implementation (`core/arch/.../memops*.c`).
12. Legitimate independent executables with isolated `memset` definitions.

The local environment has GCC 13.3 with 32-bit support. No CMake, Ninja,
Clang, cross-compilers or QEMU are installed in this sandbox; those checks are
reported as `NOT_RUN` or `BLOCKED` where applicable.

## 5. Example commands

```bash
# Static gate (same command as Gate 1 and verify.py --linters-only)
python3 tools/lint/check_freestanding_deps.py \
  --strict --baseline tools/lint/baselines/freestanding_deps.txt

# Machine-readable result
python3 tools/lint/check_freestanding_deps.py --strict --format json \
  --baseline tools/lint/baselines/freestanding_deps.txt

# Audit only changed files
python3 tools/lint/check_freestanding_deps.py --strict \
  --baseline tools/lint/baselines/freestanding_deps.txt \
  --changed-files core/services/foo/bar.c

# Use compiler metadata when a build produced it
python3 tools/lint/check_freestanding_deps.py --strict \
  --compile-commands build/host-test/compile_commands.json \
  --require-metadata
python3 tools/lint/check_freestanding_deps.py --strict \
  --depfile build/foo.d --include-trace include.txt \
  --trace-source core/services/foo/bar.c
python3 tools/lint/check_freestanding_deps.py --strict \
  --cmake-file-api build/x86_64-dev/.cmake/api/v1/reply

# Audit built native artifacts (returns BLOCKED if artifacts/tools are missing)
python3 tools/lint/audit_native_artifacts.py build/kernel.elf \
  --target-layer kernel --arch x86_64 --format json
python3 tools/lint/audit_native_artifacts.py \
  --manifest build/native-link-manifest.json --format text

# Compile/link fixtures and unit tests
python3 tools/lint/run_freestanding_fixtures.py --format text
python3 -m unittest \
  tools.lint.tests.test_check_freestanding_deps \
  tools.lint.tests.test_audit_native_artifacts \
  tools.lint.tests.test_freestanding_fixtures
```

## 6. CI integration

- Gate 1 (`repository-contracts`): runs the new checker in strict baseline mode,
  and adds the three new test files to the pytest command. The kernel build
  job post-build step audits `build-tidy/**/kernel.elf`.
- Gate 3 (optimized runtime) and Gate 4 (nightly qualification): audit produced
  `kernel.elf` artifacts after the build; missing artifacts fail as `BLOCKED`.
- `tools/agents/verify.py --linters-only` and `--changed-files` run the static
  checker. Existing strict layer-reference checks are unchanged and still pass.

## 7. Freestanding and Dependency Safety evidence

| Check | Command | Status |
|---|---|---|
| Static dependency/ownership gate with baseline | `python3 tools/lint/check_freestanding_deps.py --strict --baseline tools/lint/baselines/freestanding_deps.txt` | PASS (0 new findings, 66 recorded individual baseline entries) |
| Static gate without baseline (baseline audit) | `python3 tools/lint/check_freestanding_deps.py --no-baseline --format json` | FAIL as expected (66 pre-existing findings; see section 3) |
| Compile/link regression fixtures | `python3 tools/lint/run_freestanding_fixtures.py --format text` | PASS (12/12; local GCC supports `-m32`) |
| Checker/artifact/fixture unit tests | `python3 -m unittest tools.lint.tests.test_check_freestanding_deps tools.lint.tests.test_audit_native_artifacts tools.lint.tests.test_freestanding_fixtures` | PASS (68 tests) |
| Existing strict layer-reference check | `python3 tools/lint/check_layer_references.py --strict --baseline tools/lint/baselines/layer_references.allowlist` | PASS |
| Canonical includes / HAL direction / placement | `python3 tools/lint/check_canonical_includes.py`, `check_hal_dependency_direction.py`, `check_placement.py` | PASS |
| Agent verification entry point | `python3 tools/agents/verify.py --linters-only` | PASS for the new Freestanding Deps gate; see note below |
| Host CTest / cross-architecture builds / QEMU matrix | `ctest --preset host-test`, five-target QEMU matrix | NOT_RUN in this sandbox (CMake, cross toolchains and QEMU are unavailable) |
| Real kernel ELF artifact audit | `audit_native_artifacts.py build-tidy/**/kernel.elf --target-layer kernel` | NOT_RUN locally (CMake build unavailable); covered by Gate 1/3/4 post-build steps and by real GCC fixture artifacts |

String/memory headers used by the new fixtures: compiler freestanding
`stddef.h`/`stdint.h` and the approved Bharat runtime header
`bharat/runtime/freestanding_string.h`. Authoritative runtime targets audited:
`core/kernel/src/lib/base/string.c`, `core/lib/string/string.c`,
`core/lib/bharatlibc/src/core/{memory,string}.c`, and the approved runtime
adapter `core/lib/runtime/src/freestanding_string.c`.

Host-only PASS does not conceal a native failure: fixture 9 builds and runs a
hosted executable, then shows the freestanding link failing with unresolved
`strlen` and the artifact auditor reporting `missing-runtime-symbol`.

Missing artifacts and missing tools return `BLOCKED` with exit code 2; an
inventory-only object or archive is not treated as a link failure.
