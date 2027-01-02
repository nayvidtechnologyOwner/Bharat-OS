---
title: Portable PWM Controller, Channel Ownership and Deterministic Output Framework
status: Implemented (host validated)
owner: Driver Architecture
last_updated: 2027-01-02
tags:
  - docs
  - architecture
  - drivers
  - pwm
see_also:
  - gpio-pin-framework.md
  - driver-model-baseline.md
  - ../driver-registry-contract.md
---
# Portable PWM Controller Framework (BH-PWM-P1-001A)

## Purpose and architecture

This framework turns the PWM scaffold in `core/drivers/bus/gpio/pwm_core.c`
into a bounded, hardware-independent PWM controller engine. It reuses the
device registry, the GPIO/pinctrl ownership model from PR #1555 and the
compile-time bounds pattern. It does not add a duplicate driver framework and
it does not change the scheduler, timer architecture, capability ABI, I2C, USB,
storage, network or GUI subsystems.

![Bharat-OS PWM controller framework flow](../../assets/architecture/pwm-controller-framework.svg)

## PWM duty cycle model

![PWM duty cycle waveforms](../../assets/architecture/pwm-duty-cycle.svg)

PWM controls average output by changing the active duration of each pulse.
Physical power delivery depends on the electrical circuit and attached device.
The framework stores period and duty in integer hardware ticks. It does not
claim physical waveform accuracy or hardware timing qualification from host
tests.

| Industry | Future application |
|---|---|
| Robotics | DC motors and servo control |
| Automotive | Fans, pumps, lighting and actuator-control foundations |
| Electric vehicles | Motor-controller interface foundations and thermal management |
| Industrial automation | Valve, actuator and process-control signals |
| Consumer electronics | LED brightness and display backlights |
| Desktop and servers | Cooling fan-speed control |
| Semiconductor platforms | Hardware peripheral qualification |
| Drones | Motor and servo-control interfaces, subject to hardware timing and safety validation |

## Layers and files

| File | Role |
|---|---|
| `pwm_config.h` | Compile-time bounds. All state is static. |
| `pwm_core.h`, `pwm_core.c` | Controller registry, channel ownership, generation handles, capability validation, configuration engine, rollback, fault reporting, shared timer checks, optional pinctrl pin ownership, safe shutdown. |
| `pwm_virtual.h`, `pwm_virtual.c` | Reusable virtual PWM backend with deterministic waveform sampling, simulated time and fault injection. |
| `quality/tests/pwm/` | Host tests, stress run, core-only feature-disabled build and host demonstrations. |

Feature gates preserve `BHARAT_ENABLE_PWM` and add `BHARAT_ENABLE_PWM_VIRTUAL`.
The PWM core compiles without pinctrl and without the virtual backend with
`-DBH_PWM_NO_PINCTRL`; this is exercised by `test_pwm_core_only`.

## Capability model

`bh_pwm_controller_desc_t` describes controllers with:

- Channel count and per-channel optional capability overrides.
- Input source clock frequency (`source_clock_hz`).
- Counter width (`1..32` bits).
- Minimum and maximum period ticks (bounded by the counter width).
- Supported clock divisors as a bit mask (`bit n = divide by 2^n`).
- Capability bits: synchronized update, hardware fault reporting, safe
  disable, active-high, active-low, period update while active, complementary
  outputs, dead time, one-shot pulse and emergency stop.
- Optional shared timer-group map. Channels in the same group share one period
  register. The core rejects a different period on one channel while another
  channel in that group is enabled (`-SYS_EBUSY`) before any backend call.
- Optional per-channel board pin map.

Unsupported configurations are rejected with `-SYS_ENOSYS` before reaching
hardware operations.

## Channel ownership and security boundary

`bh_pwm_channel_acquire()` validates controller identity, lifecycle state,
channel range, owner and pin ownership, then returns a generation-aware handle:

```c
typedef struct {
    bh_pwm_controller_id_t controller_id;
    uint32_t channel;
    uint32_t generation;
    bh_pwm_owner_t owner;
} bh_pwm_handle_t;
```

Every operation re-validates the handle against the live channel record:

- Unknown or removed controller: `-SYS_ENODEV`
- Invalid channel number or argument: `-SYS_EINVAL`
- Channel already acquired: `-SYS_EBUSY`
- Forged owner on a live handle: `-SYS_EPERM`
- Released, stale or zeroed handle: `-SYS_ENOENT`
- Faulted channel: `-SYS_EIO`
- Unsupported capability: `-SYS_ENOSYS`
- Backend failure: `-SYS_EIO`

Generation numbers increase on every acquire and release, so an old handle
cannot access a newly allocated channel even for the same controller and
channel number.

**Security boundary:** owner identifiers are internal coordination tokens.
They reject conflicting driver use and stale handles. They are NOT a
replacement for kernel capability authorization. The caller must authorize the
capability before calling this framework.

Controller removal safely disables every active channel through the backend
`disable` operation with its configured safe raw level, releases linked pin
ownership, invalidates every handle and removes the controller.

## Configuration engine and integer arithmetic

`bh_pwm_config_t` selects exactly one period source and exactly one duty
source:

| Period source | Duty source |
|---|---|
| `period_ticks` | `duty_ticks` |
| `period_ns` | `duty_ns` |
| `frequency_hz` | `duty_permille` (0..1000) |

Configuration also carries clock divisor (0 = automatic), polarity, enable
state, safe inactive logical level, optional complementary and one-shot flags,
and optional dead time.

Validation rules (no silent clamping):

- Zero period or frequency is rejected with `-SYS_EINVAL`.
- Duty greater than period is rejected.
- A positive duty duration that maps to zero ticks (underflow) is rejected.
- 64-bit intermediate multiplication overflow of the tick quotient is rejected.
- Period ticks must be within the counter width and controller min/max bounds.
- Explicit clock divisors must be power-of-two divisors present in the
  controller mask (`-SYS_ENOSYS` otherwise). Automatic selection tries the
  smallest supported divisor that produces a valid period.
- Unsupported polarity or channel feature is rejected with `-SYS_ENOSYS`.
- Shared timer-group period conflicts are rejected with `-SYS_EBUSY`.

All arithmetic uses integers. Period and duty resolution use a bounded
64-by-32 division helper instead of a 64-bit division operator or compiler
runtime helper. Clock divisors are applied by shift. The virtual backend uses
a bounded modulo helper. There are no `/` or `%` operators in the production
PWM sources.

## Deterministic output transitions

`bh_pwm_channel_configure()` classifies the transition before any backend call:

- Initial configuration before activation programs period, duty, polarity and
  dead time, then enables only when requested.
- A duty-only update on an active channel calls only `set_duty`. It does not
  stop the channel (`requires_stop = false`).
- A period, polarity or dead-time change on an active channel:
  - uses `synchronize()` when the channel has `BH_PWM_CAP_SYNC_UPDATE` and the
    backend provides it (`synchronized = true`, `requires_stop = false`);
  - otherwise safely disables the channel to the safe state, applies the new
    configuration, and enables again when requested (`requires_stop = true`).
- `BH_PWM_CAP_PERIOD_UPDATE` allows a period-only update without stop when the
  backend advertises it.

On a forward failure the core restores the previous applied configuration and
enable state. If rollback succeeds, the original error is returned and the old
configuration remains. If rollback also fails, the channel is marked faulted
with `BH_PWM_FAULT_ROLLBACK` and returns `-SYS_EIO`.

`bh_pwm_channel_get_fault()` combines core fault flags with backend fault
reporting when `BH_PWM_CAP_HW_FAULT` is present. Fault flags include hardware
fault, rollback failure, emergency stop and safe-disable failure.

Glitch-free claims are limited to what the selected backend advertises. The
virtual backend reports requested synchronized updates; it does not model
analog glitches.

## GPIO and pinctrl integration

`bh_pwm_pinmap_t` is board/product data passed in the controller descriptor.
It contains the pinctrl controller id, pin number, alternate function and
electrical configuration. `pinctrl_id == 0` marks an internal channel with no
physical pin.

On channel acquire, the core calls `bh_pinctrl_pin_configure()` with the PWM
owner token before any PWM backend call:

- A pin owned by a GPIO or another alternate-function user is rejected with
  `-SYS_EBUSY` and no PWM backend call occurs.
- Pinctrl configuration failure returns the error and rolls back the alternate
  claim.
- If the PWM backend's initial safe-disable call fails, the core releases the
  pinctrl alternate claim before returning the error.

On channel release and controller removal, the backend is told to drive the
safe output level and `bh_pinctrl_pin_release()` restores the safe pin state
(GPIO function, default electrical settings) and releases ownership.

No board-specific pin mapping is hardcoded in the generic PWM core.

## Virtual PWM backend

`bh_pwm_virtual_t` is caller-allocated (static storage). It supports:

- Multiple channels, configurable source clock, counter width and divisor mask.
- Independent and shared timer-group configurations.
- Active-high and active-low waveforms.
- Deterministic simulated time through `bh_pwm_virtual_advance()`; no sleeps
  and no wall-clock reads.
- Waveform sampling at an explicit phase with `bh_pwm_virtual_sample()` and
  current raw output with `bh_pwm_virtual_get_output()`.
- Configuration failure injection (persistent and one-shot masks), enable and
  disable failure injection, channel fault injection and device disappearance.
- Backend call counters (`backend_calls` and per-operation counters) to prove
  rejected operations never reach the backend.

## Advanced capability foundations

Capability-gated foundations are present for complementary outputs, dead-time
configuration, synchronized multi-channel updates, one-shot pulse selection
and emergency-stop handling. `bh_pwm_controller_synchronize()` and
`bh_pwm_channel_emergency_stop()` return `-SYS_ENOSYS` when the controller or
channel does not advertise the capability. No hardware timing guarantee is
emulated with software delays or busy loops.

## Host demonstrations

`quality/tests/pwm/pwm_demos.c` runs five demonstrations through the production
interfaces and prints `PWM_DEMOS_PASS`:

1. LED brightness control across 0, 25, 50, 75 and 100 percent duty.
2. Virtual fan-speed control at 25 kHz with sampled duty.
3. Two independently configured PWM outputs.
4. Safe simulated actuator shutdown, including an integer mapping from a
   normalized motor-control output in `[-1000, 1000]` to duty permille.
5. GPIO/PWM pin ownership conflict handling through pinctrl.

All demonstrations use simulated actuators only. They do not qualify a
physical motor, automotive controller or physical PWM waveform.

## Static memory footprint

Measured on host x86_64 GCC 13.3 with `sizeof`; no heap allocation is used.

| Configuration | Controller slot | Channel record | Core total | Virtual controller struct |
|---|---:|---:|---:|---:|
| Default (4 controllers x 8 channels) | 968 B | 76 B | 3872 B | 760 B |
| Small MCU (1 controller x 2 channels) | 288 B | 76 B | 288 B | 304 B |
| Larger GP (8 controllers x 16 channels) | 1872 B | 76 B | 14976 B | 1376 B |

Boards reduce the tables by overriding `BH_PWM_MAX_CONTROLLERS` and
`BH_PWM_MAX_CHANNELS_PER_CONTROLLER` in `pwm_config.h`. Core-only builds omit
the optional virtual backend and pinctrl dependency.

## THEJAS32 adaptation requirements

The existing `core/drivers/thejas32/thejas32_pwm.c` implementation is a thin
register helper. It was reviewed and left unchanged because the active
ARIES v3 qualification work touches THEJAS32 hardware sources. Its adaptation
requirements for a coordinated follow-up are:

1. Wrap the channel registers (`CTRL`, `PERIOD`, `DUTY`) in a
   `bh_pwm_controller_ops_t` backend. `set_period`, `set_duty`, `enable` and
   `disable` are mandatory.
2. Decide and document the hardware capabilities: source clock, counter width,
   minimum and maximum period ticks, supported clock divisors, polarity
   support (the current register layout offers no polarity bit), synchronized
   update support, hardware fault reporting and safe-disable capability.
3. Replace silent clamping in `thejas32_pwm_config()` (duty clamped to period)
   and `thejas32_pwm_set_duty_pct()` (percent clamped to 100) with core
   validation. The core rejects invalid input instead of clamping.
4. Map the safe inactive raw level to the hardware output state in `disable`.
   Register the controller through `bh_pwm_controller_register()`.
5. Provide board pinmux mappings through `bh_pwm_pinmap_t` and
   `bh_pinctrl_apply_table()` instead of hardcoding pins.
6. Keep the existing `thejas32_pwm_*` helper functions temporarily for the
   experience apps until those apps migrate to channel handles. Do not change
   physical-board binding in this framework PR.

## Validation status

| Item | Status | Evidence |
|---|---|---|
| Controller registration, capabilities, discovery | PASS | `test_pwm_framework` |
| Multiple controllers, independent channel numbers | PASS | `test_pwm_framework` |
| Channel acquire/release, duplicate claim, wrong owner, stale handle | PASS | `test_pwm_framework` |
| Invalid controller identity and channel number | PASS | `test_pwm_framework` |
| Zero period, invalid duty, zero/full duty | PASS | `test_pwm_framework` |
| Frequency, overflow/underflow, divisor bounds, counter width | PASS | `test_pwm_framework` |
| Unsupported polarity, feature-disabled capabilities | PASS | `test_pwm_framework`, `test_pwm_core_only` |
| Shared timer conflict and independent channel configuration | PASS | `test_pwm_framework` |
| Enable/disable, active duty update, period update reporting | PASS | `test_pwm_framework` |
| Configuration failure rollback and fault marking | PASS | `test_pwm_framework` |
| GPIO/PWM pinmux conflict, pinctrl rollback and safe pin restore | PASS | `test_pwm_framework` |
| Controller removal with active channels, safe state restoration | PASS | `test_pwm_framework` |
| Virtual waveform verification and simulated time | PASS | `test_pwm_framework`, `pwm_demos` |
| Resource exhaustion and slot reuse | PASS | `test_pwm_framework` |
| 100,000-operation channel configuration/lifecycle stress | PASS | `test_pwm_framework` |
| Backend call counters prove rejected operations skip callbacks | PASS | `test_pwm_framework` |
| Host demonstrations (5 scenarios) | PASS | `pwm_demos` |
| ASan and UBSan | PASS | GCC 13 `-fsanitize=address,undefined` |
| Existing GPIO/pinctrl regression tests | PASS | `test_gpio_framework`, `gpio_button_led_demo`, `test_gpio_core_only` |
| Freestanding compile at O0/O2 | PASS | GCC 13 `-ffreestanding -fno-builtin` |
| Freestanding `-nostdlib` link and symbol audit | PASS | x86_64 host, no libc symbols |
| CMake test target registration | NOT_RUN | CMake not available in this environment |
| ARM32 / RISC-V32 / ARM64 / RISC-V64 / x86_64 QEMU matrix | BLOCKED | Cross compilers and QEMU not installed |
| Physical board PWM qualification | NOT_RUN | Requires real hardware; virtual tests do not qualify physical timing |

## Freestanding and Dependency Safety

- **String/memory header used:** none. Production files include only
  `<stdint.h>`, `<stddef.h>`, `<stdbool.h>`, local PWM/GPIO headers and
  `bharat/uapi/sys_errno.h`. No `<string.h>` and no string/memory functions.
- **Authoritative library target used:** `bharatos_driver_bus` for production
  (`pwm_core.c`, and `pwm_virtual.c` under `BHARAT_ENABLE_PWM_VIRTUAL`).
  Host test stubs exist only in `quality/tests/pwm`.
- **Host test results:** PASS (`test_pwm_framework`, `pwm_demos`,
  `test_pwm_core_only`; GPIO regressions PASS).
- **Freestanding compilation results:** PASS at `-O0` and `-O2` with
  `-std=c11 -ffreestanding -fno-builtin -Wall -Wextra -Werror
  -Werror=implicit-function-declaration`.
- **Freestanding link results:** PASS for a `-nostdlib` x86_64 link of
  `pwm_core.c`, `pwm_virtual.c`, `pinctrl_core.c` and `gpio_core.c` with
  host stub definitions for the legacy shim.
- **Undefined and duplicate symbol audit:** `nm -u` on `pwm_core.o` and
  `pwm_virtual.o` at `-O0` and `-O2` shows only framework calls
  (`bh_pinctrl_pin_configure`, `bh_pinctrl_pin_release`,
  `bh_pwm_controller_register`, `bh_pwm_controller_unregister`) plus the
  existing legacy shim references `device_register` and `driver_register`.
  No `memcpy`, `memset`, `memmove`, libc or 64-bit division helpers appear.
  `pwm_core.c` compiled with `BH_PWM_NO_PINCTRL` references only the legacy
  shim symbols. No duplicate symbol definitions were added.
- **Architecture build results:** native x86_64 host PASS only. ARM64, ARM32,
  RISC-V64 and RISC-V32 cross builds are BLOCKED (toolchains unavailable).
  The core avoids 64-bit division helpers and 32-bit division instructions;
  this is intended to prevent `__aeabi_uldivmod`/`__udivdi3` style link
  failures, but native ARM32/RISC-V32 linkage was not executed.
- **Blocked verification cause:** CMake, cross-compilers, QEMU and Renode are
  not installed in this environment.
