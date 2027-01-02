# BH-VEGA-P0-014B — ARIES v3.0 THEJAS32 I2C Model & Environmental Sensor (APP_002) Qualification Report

## 1. Objective & Scope

This report documents the register-level THEJAS32 I2C peripheral model (`Thejas32I2c`), the deterministic synthetic virtual I2C environmental sensor (`Thejas32EnvSensor`), and the end-to-end qualification of the Bharat-OS ARIES v3.0 environmental sensor monitor application (`APP_002`, `experience/apps/aries_v3/app02_sensor_monitor.c`).

## 2. THEJAS32 I2C Register Model & Virtual Sensor Assumptions

The `Thejas32I2c` controller model (`delivery/targets/renode/Thejas32Peripherals.cs`, registered as `i2c0` at `0x10000800` and `i2c1` at `0x10000900` in `delivery/targets/renode/thejas32.repl`) implements the OpenCores-compatible register interface defined in `core/drivers/thejas32/thejas32_i2c.h` and `platform/boards/aries_v3/board.yaml`:

| Register | Offset | Access | Driver / Hardware Basis | Simulation Model Behavior |
|---|---:|---|---|---|
| `PRER_LO` | `0x00` | R/W | Prescaler low byte | Stores bits `[7:0]` |
| `PRER_HI` | `0x04` | R/W | Prescaler high byte | Stores bits `[7:0]` |
| `CTR` | `0x08` | R/W | Control (`EN=0x80`, `IEN=0x40`) | Enables/disables controller transaction processing |
| `TXR` / `RXR` | `0x0C` | W / R | Transmit / Receive byte | Holds 7-bit address+R/W or data byte |
| `CR` / `SR` | `0x10` | W / R | Command (`STA/STO/RD/WR/NACK/IACK`) / Status (`RXACK/BUSY/TIP/IF`) | Drives START, repeated START, STOP, ACK/NACK, TIP delay, and stuck-bus faults |
| Out-of-range / unaligned | `> 0x10` | — | Unmapped | Logged as warning, increments `InvalidAccessCount`, reads `0`, writes ignored |

### Virtual Environmental Sensor (`Thejas32EnvSensor`)
- Attached to `i2c0` at 7-bit address `0x44` in `delivery/targets/renode/aries_v3.repl`.
- Explicitly identified as a **deterministic synthetic I2C test peripheral**, not a commercial SHT31 protocol implementation.
- Default 4-byte fixture `[0x03, 0x12, 0x0A, 0x34]` produces `temp_x10=253` (25.3 °C) and `hum_x10=460` (46.0 %) via `app02_sensor_monitor.c`, distinct from the application's fallback constants (`250`, `450`).
- Supports presence/absence (`Present`), address/data NACK injection (`ForceAddressNack`, `ForceDataNack`), configurable transfer delay (`TransferDelayReads`), and stuck-bus timeout injection (`ForceStuckBus`).

## 3. APP_002 Qualification & Fault Handling Evidence

Target: `delivery/targets/renode/riscv32_aries_v3_sensor.yaml` (`BHARAT_ARIES_APP=APP_002`, RV32IM + Zicsr).

### Normal Operation Sequence (UART + Independent Renode Monitor State)
1. **Boot**: `[UART] BOOT: kernel_main reached (Bharat-OS Native RT / ARIES v3.0)`
2. **I2C0 Init & Periodic Acquisition**:
   - `thejas32_i2c_init(THEJAS32_I2C0_BASE, 100000000UL, 100000UL)` programs `PRER = 0x00C7` (`199`) and enables `CTR = 0x80`.
   - `task_sensor_acquire` (period `100 ms`) reads 4 bytes from `0x44` over MMIO; `task_sensor_telemetry` (period `200 ms`) logs `[APP-002] ts=... SRC=HW_I2C temp_x10=253 hum_x10=460`.
   - Final marker: `[APP-002] Sensor monitor verified (rx=4 i2c_faults=0): PASS` and `SCENARIO_COMPLETE: PASS`.
3. **Post-Run Monitor Verification (`sysbus.i2c0 DumpState`, `sysbus.i2c0.envSensor DumpState`)**:
   - `I2C en=True prer=0x00C7 state=IDLE sr=0x01 starts=8 rep_starts=0 stops=8 tx_bytes=0 rx_bytes=32 acks=32 nacks=8 txns=8 faults=0 invalid=0 last_addr=0x44 addrs=[0x44]`
   - `EnvSensor present=True addr_nack=False data_nack=False stuck=False delay=0 rd_txns=8 wr_txns=0 bytes_rd=32 bytes_wr=0 fixture=[0x03,0x12,0x0A,0x34]`

### Fault & Recovery Qualification
- When `envSensor` is marked absent (`SetDevicePresent 0x44 false`), `APP_002` receives NACK (`-3`), increments `i2c_faults`, emits `SRC=SIM_FIXTURE(I2C_UNAVAILABLE)`, and remains responsive.
- Restoring `SetDevicePresent 0x44 true` mid-run demonstrates recovery to `SRC=HW_I2C temp_x10=253 hum_x10=460`.
- Negative test (`test_app002_fallback_only_fails_qualification`) confirms suppressing peripheral reads causes `runner_renode.py` to report `FAIL`.
- Audited `core/drivers/thejas32/thejas32_i2c_adapter.c`: `wait_tip()` now fails closed (`-1` / `I2C_ERR_TIMEOUT`) when `TIP` is set and `hw_ops->now_ms` is unavailable, preventing unbounded polling.

### Firmware Footprint (`APP_002`, `Release` / `RT_POOL`)
- `text`: `14,440 B`
- `rodata`: `1,000 B`
- `data`: `12 B`
- `bss`: `3,804 B`
- `heap`: `16,384 B`
- `stack`: `4,096 B`
- **Total SRAM used**: `39,808 B` / `256,000 B` (`216,192 B` headroom)

## 4. Qualification Matrix & Limitations

| Check | Status | Notes |
|---|---|---|
| `Thejas32I2c` register R/W, prescaler, ACK/NACK, START/STOP, repeated START, isolation, removal, invalid access, delay/fault, reset | **PASS** | `quality/tests/aries_v3/test_thejas32_i2c_renode.py` |
| `APP_002` normal Renode qualification + independent `i2c0`/`envSensor` state | **PASS** | `riscv32_aries_v3_sensor.yaml` + `runner_renode.py` |
| `APP_002` fault injection & mid-run recovery | **PASS** | `test_app002_fault_and_recovery_renode` |
| Negative test (fallback-only path fails qualification) | **PASS** | `test_app002_fallback_only_fails_qualification` |
| `thejas32_i2c_adapter` missing-clock fail-closed host test | **PASS** | `test_thejas32_i2c_adapter` |
| Physical ARIES v3.0 board & physical I2C sensor execution | **NOT_RUN** | Simulation-only; no physical hardware attached |
