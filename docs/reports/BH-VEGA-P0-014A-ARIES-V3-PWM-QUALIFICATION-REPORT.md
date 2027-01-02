# BH-VEGA-P0-014A — ARIES v3.0 PWM Hardware Modeling & Robotics Safe-State Qualification Report

## 1. Objective & Scope

This report documents the implementation of the register-level THEJAS32 PWM peripheral model (`Thejas32Pwm`) in Renode and the end-to-end qualification of the Bharat-OS ARIES v3.0 robotics application (`APP_004`, `experience/apps/aries_v3/app04_robotics.c`).

## 2. THEJAS32 PWM Register Model & Simulation Assumptions

The `Thejas32Pwm` peripheral model (`delivery/targets/renode/Thejas32Peripherals.cs`, registered as `pwm` at `0x10400000` in `delivery/targets/renode/thejas32.repl`) implements the register layout defined in `core/drivers/thejas32/thejas32_pwm.h` and `platform/boards/aries_v3/board.yaml`:

| Parameter / Register | Value / Offset | Access | Documented / Driver Basis | Simulation Model Behavior |
|---|---:|---|---|---|
| Base Address / Window | `0x10400000` / `0x1000` | MMIO | `thejas32_pwm.h`, `board.yaml` | 32-bit `IDoubleWordPeripheral` |
| Channel Count / Stride | `8` / `0x10` | — | `THEJAS32_PWM_CHANNELS = 8U` | Independent state for channels `0..7` |
| `CTRL(ch)` | `ch * 0x10 + 0x00` | R/W | Bit 0 enable (`1`) / disable (`0`) | Stores 32-bit value; bit 0 gates `IsChannelEnabled(ch)` and `Output{0..7}` |
| `PERIOD(ch)` | `ch * 0x10 + 0x04` | R/W | Period in timer ticks | Stores 32-bit period; readback returns programmed value |
| `DUTY(ch)` | `ch * 0x10 + 0x08` | R/W | Duty in timer ticks | Stores 32-bit duty; `GetChannelDutyPercent(ch) = (duty * 100) / period` |
| Reserved / Out-of-range | `+0x0C` / `>= 0x80` | — | Unmapped / reserved | Logged as warning, increments `InvalidAccessCount`, reads `0`, writes ignored |

### Documented Hardware Behavior vs. Simulation Assumptions
- **Modeled (Register-Accurate)**: 8 independent channels, 32-bit `CTRL`/`PERIOD`/`DUTY` read/write, enable/disable transitions, `Output{0..7}` active state (`enabled && period > 0 && duty > 0`), peripheral reset, and invalid channel/offset handling.
- **Not Modeled (Simulation Assumption)**: Cycle-accurate electrical PWM waveform toggling, dead-time insertion, and physical motor/encoder dynamics. Encoder input in `APP_004` is **simulated** (`task_encoder_poll()` stops incrementing `encoder_ticks` after `300 ms`).

## 3. APP_004 Robotics Safe-State Qualification Evidence

Target: `delivery/targets/renode/riscv32_aries_v3_robotics.yaml` (`BHARAT_ARIES_APP=APP_004`, RV32IM + Zicsr).

### Execution Sequence Observed (UART + Independent Renode Peripheral Logs)
1. **Boot**: `[UART] BOOT: kernel_main reached (Bharat-OS Native RT / ARIES v3.0)`
2. **PWM Channel 0 Init**:
   - `[STDOUT] pwm: PWM ch0 PERIOD=10000`
   - `[STDOUT] pwm: PWM ch0 ENABLED (ctrl=0x1, period=10000, duty=0, duty_pct=0%)`
3. **40% Duty Cycle Programmed**:
   - `[STDOUT] pwm: PWM ch0 DUTY=4000 (duty_pct=40%)`
4. **Simulated Stale Encoder Fault & Safe-State Transition**:
   - `[STDOUT] pwm: PWM ch0 DISABLED (ctrl=0x0, period=10000, duty=4000, duty_pct=40%)`
   - `[UART] [APP-004] FAULT=STALE_ENCODER -> SAFE_STATE`
5. **Post-Fault Monitor Verification (`sysbus.pwm DumpState`)**:
   - `PWM total_writes=10 invalid_accesses=0 | ch0: ctrl=0x0 enabled=False output_active=False period=10000 duty=4000 duty_pct=40% en_cnt=1 dis_cnt=1`
   - Confirms channel 0 was enabled once (`en_cnt=1`), disabled once (`dis_cnt=1`), and never reactivated after entering safe state.

### Firmware Footprint (`APP_004`, `Release` / `RT_POOL`)
- `text`: `13,108 B`
- `rodata`: `1,004 B`
- `data`: `12 B`
- `bss`: `3,592 B`
- `heap`: `16,384 B`
- `stack`: `4,096 B`
- **Total SRAM used**: `38,264 B` / `256,000 B` (`217,736 B` headroom)

## 4. Qualification Matrix & Limitations

| Check | Status | Notes |
|---|---|---|
| `Thejas32Pwm` register R/W, 40% duty, isolation, invalid access, reset | **PASS** | `quality/tests/aries_v3/test_thejas32_pwm_renode.py` |
| `APP_004` Renode boot, 40% duty, stale-encoder safe-state disable | **PASS** | `riscv32_aries_v3_robotics.yaml` + `sysbus.pwm DumpState` |
| Negative test (removing `thejas32_pwm_disable()` fails qualification) | **PASS** | `test_app004_missing_pwm_disable_fails_qualification` |
| Physical ARIES v3.0 board execution | **NOT_RUN** | No physical board attached in VM/CI |
| Electrical PWM waveform (oscilloscope) & physical encoder/actuator | **NOT_RUN** | Simulation-only; encoder is software-simulated in `APP_004` |
