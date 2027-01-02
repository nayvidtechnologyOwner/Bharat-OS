"""Automated Renode regression, fault, and qualification tests for THEJAS32 I2C & APP_002."""

from __future__ import annotations

import json
import os
import shutil
import socket
import subprocess
import threading
import time
from pathlib import Path

import pytest

from tools.runners.runner_renode import find_free_port, find_renode_executable, run_renode

REPO_ROOT = Path(__file__).resolve().parent.parent.parent.parent


def _require_renode() -> Path:
    renode_bin = find_renode_executable()
    if not renode_bin:
        pytest.skip("Renode executable not found on host; skipping Renode I2C tests")
    return renode_bin


def _run_renode_monitor_script(renode_bin: Path, commands: list[str], timeout_sec: int = 20) -> str:
    """Execute a list of Renode monitor commands and return combined stdout/stderr."""
    script_text = "\n".join(commands) + "\nquit\n"
    proc = subprocess.run(
        [str(renode_bin), "--plain", "--disable-gui", "--console"],
        input=script_text,
        capture_output=True,
        text=True,
        timeout=timeout_sec,
        cwd=str(REPO_ROOT),
        check=False,
    )
    return proc.stdout + "\n" + proc.stderr


def _build_app002_elf(build_dir: Path) -> Path:
    """Configure and build RV32IM kernel.elf for APP_002 in build_dir."""
    cmake_args = [
        "cmake",
        "-S",
        str(REPO_ROOT),
        "-B",
        str(build_dir),
        "-G",
        "Ninja",
        f"-DCMAKE_TOOLCHAIN_FILE={REPO_ROOT / 'delivery/cmake/toolchains/riscv32-elf.cmake'}",
        "-DBHARAT_ARCH_FAMILY=RISCV32",
        "-DBHARAT_TARGET_BOARD=aries_v3",
        "-DBHARAT_DEVICE_PROFILE=RTOS",
        "-DBHARAT_PERSONALITY_PROFILE=NATIVE",
        "-DBHARAT_ISA_BASELINE=RV32IM",
        "-DBHARAT_MAX_CORES=1",
        "-DBHARAT_PROFILE_NONE=ON",
        "-DBHARAT_USERSPACE_RUNTIME_MODEL=DIRECT",
        "-DBHARAT_BOOT_GUI=OFF",
        "-DBHARAT_KMEM_ALLOCATOR=RT_POOL",
        "-DBHARAT_ENABLE_KERNEL_SELFTESTS=OFF",
        "-DBHARAT_ARIES_APP=APP_002",
        "-DCMAKE_BUILD_TYPE=Release",
    ]
    subprocess.run(cmake_args, check=True, cwd=str(REPO_ROOT))
    subprocess.run(
        ["cmake", "--build", str(build_dir), "--target", "kernel.elf", f"-j{os.cpu_count() or 2}"],
        check=True,
        cwd=str(REPO_ROOT),
    )
    elf_path = build_dir / "kernel" / "kernel.elf"
    assert elf_path.is_file()
    return elf_path


def test_thejas32_i2c_renode_registers_protocol_and_faults():
    """Verify Thejas32I2c reset, prescaler, ACK/NACK, data xfer, START/STOP, repeated START, isolation, removal, invalid access, and timeout fault."""
    renode_bin = _require_renode()
    thejas_cs = (REPO_ROOT / "delivery/targets/renode/Thejas32Peripherals.cs").resolve()
    aries_repl = (REPO_ROOT / "delivery/targets/renode/aries_v3.repl").resolve()

    commands = [
        "using sysbus",
        "mach create",
        f"include @{thejas_cs}",
        f"machine LoadPlatformDescription @{aries_repl}",
        # 1. Controller initial / reset state
        "echo '=== INITIAL_STATE ==='",
        "sysbus.i2c0 DumpState",
        "sysbus.i2c1 DumpState",
        "sysbus.i2c0.envSensor DumpState",
        # 2. Prescaler read/write and enable
        "echo '=== PRESCALER_AND_ENABLE ==='",
        "sysbus WriteDoubleWord 0x10000808 0x00",  # CTR = 0 (disable)
        "sysbus WriteDoubleWord 0x10000800 0xC7",  # PRER_LO = 0xC7
        "sysbus WriteDoubleWord 0x10000804 0x01",  # PRER_HI = 0x01
        "sysbus WriteDoubleWord 0x10000808 0x80",  # CTR = 0x80 (enable)
        "sysbus ReadDoubleWord 0x10000800",
        "sysbus ReadDoubleWord 0x10000804",
        "sysbus ReadDoubleWord 0x10000808",
        "sysbus.i2c0 IsEnabled",
        "sysbus.i2c0 Prescaler",
        # 3. Address ACK + write + repeated START + read + STOP on 0x44
        "echo '=== DATA_XFER_AND_REP_START ==='",
        "sysbus.i2c0.envSensor SetTemperatureHumidityFixture 262 475",
        # Write addr 0x44 (W) + 1 byte 0xAA
        "sysbus WriteDoubleWord 0x1000080C 0x88",  # (0x44 << 1) | 0
        "sysbus WriteDoubleWord 0x10000810 0x90",  # STA | WR
        "sysbus ReadDoubleWord 0x10000810",        # SR (RXACK=0)
        "sysbus WriteDoubleWord 0x1000080C 0xAA",
        "sysbus WriteDoubleWord 0x10000810 0x10",  # WR
        "sysbus ReadDoubleWord 0x10000810",
        # Repeated START + Read addr 0x44 (R) + read 2 bytes + NACK+STOP
        "sysbus WriteDoubleWord 0x1000080C 0x89",  # (0x44 << 1) | 1
        "sysbus WriteDoubleWord 0x10000810 0x90",  # STA | WR (repeated START)
        "sysbus ReadDoubleWord 0x10000810",
        "sysbus WriteDoubleWord 0x10000810 0x20",  # RD (ACK)
        "sysbus ReadDoubleWord 0x1000080C",        # RXR -> byte 0 (262-250 = 12 = 0x0C)
        "sysbus WriteDoubleWord 0x10000810 0x20",  # RD (ACK)
        "sysbus ReadDoubleWord 0x1000080C",        # RXR -> byte 1 (0x12)
        "sysbus WriteDoubleWord 0x10000810 0x68",  # RD | NACK | STO
        "sysbus ReadDoubleWord 0x1000080C",        # RXR -> byte 2 (475-450 = 25 = 0x19)
        "sysbus.i2c0 DumpState",
        "sysbus.i2c1 DumpState",                   # Device isolation: i2c1 untouched
        # 4. Address NACK (unmapped address 0x55)
        "echo '=== ADDR_NACK ==='",
        "sysbus WriteDoubleWord 0x1000080C 0xAA",  # (0x55 << 1) | 0
        "sysbus WriteDoubleWord 0x10000810 0x90",  # STA | WR
        "sysbus ReadDoubleWord 0x10000810",        # SR bit 7 (RXACK=1)
        "sysbus WriteDoubleWord 0x10000810 0x40",  # STO
        # 5. Device removal (Present = false) -> NACK on 0x44
        "echo '=== DEVICE_REMOVAL ==='",
        "sysbus.i2c0 SetDevicePresent 0x44 false",
        "sysbus WriteDoubleWord 0x1000080C 0x89",
        "sysbus WriteDoubleWord 0x10000810 0x90",
        "sysbus ReadDoubleWord 0x10000810",        # SR bit 7 (RXACK=1)
        "sysbus WriteDoubleWord 0x10000810 0x40",  # STO
        "sysbus.i2c0 SetDevicePresent 0x44 true",
        # 6. Invalid register access
        "echo '=== INVALID_ACCESS ==='",
        "sysbus WriteDoubleWord 0x10000820 0xDEADBEEF",
        "sysbus ReadDoubleWord 0x10000820",
        "sysbus.i2c0 InvalidAccessCount",
        # 7. Transfer delay & stuck-bus timeout fault injection
        "echo '=== DELAY_AND_FAULT ==='",
        "sysbus.i2c0 TransferDelayReads 2",
        "sysbus WriteDoubleWord 0x1000080C 0x89",
        "sysbus WriteDoubleWord 0x10000810 0x90",
        "sysbus ReadDoubleWord 0x10000810",        # TIP=1 (delay 2 -> 1)
        "sysbus ReadDoubleWord 0x10000810",        # TIP=0 (delay 1 -> 0)
        "sysbus WriteDoubleWord 0x10000810 0x40",
        "sysbus.i2c0 TransferDelayReads 0",
        "sysbus.i2c0 ForceBusStuck true",
        "sysbus WriteDoubleWord 0x1000080C 0x89",
        "sysbus WriteDoubleWord 0x10000810 0x90",
        "sysbus ReadDoubleWord 0x10000810",        # TIP=1 (0x02) + BUSY=1 (0x40)
        "sysbus.i2c0 BusState",
        # 8. Controller reset
        "echo '=== RESET_STATE ==='",
        "sysbus.i2c0 Reset",
        "sysbus.i2c0 DumpState",
    ]

    output = _run_renode_monitor_script(renode_bin, commands)

    def section(name: str, next_name: str | None = None) -> str:
        start = output.index(f"=== {name} ===")
        end = output.index(f"=== {next_name} ===") if next_name else len(output)
        return output[start:end]

    s_init = section("INITIAL_STATE", "PRESCALER_AND_ENABLE")
    assert "I2C en=False prer=0x0000 state=IDLE sr=0x00 starts=0" in s_init
    assert "EnvSensor present=True" in s_init

    s_prer = section("PRESCALER_AND_ENABLE", "DATA_XFER_AND_REP_START")
    assert "0x000000C7" in s_prer
    assert "0x00000001" in s_prer
    assert "0x00000080" in s_prer
    assert "True" in s_prer
    assert "0x000001C7" in s_prer

    s_xfer = section("DATA_XFER_AND_REP_START", "ADDR_NACK")
    assert "0x0000000C" in s_xfer  # temp_x10=262 -> 0x0C
    assert "0x00000012" in s_xfer
    assert "0x00000019" in s_xfer  # hum_x10=475 -> 0x19
    assert "rep_starts=1" in s_xfer
    assert "tx_bytes=1 rx_bytes=3" in s_xfer
    assert "txns=1" in s_xfer
    assert "I2C en=False prer=0x0000 state=IDLE sr=0x00 starts=0" in s_xfer  # i2c1 isolated

    s_nack = section("ADDR_NACK", "DEVICE_REMOVAL")
    assert "0x00000081" in s_nack or "0x000000C1" in s_nack  # RXACK (bit 7) set

    s_rem = section("DEVICE_REMOVAL", "INVALID_ACCESS")
    assert "0x00000081" in s_rem or "0x000000C1" in s_rem  # RXACK (bit 7) set

    s_inv = section("INVALID_ACCESS", "DELAY_AND_FAULT")
    assert "I2C invalid write at offset 0x20 val=0xDEADBEEF" in s_inv
    assert "I2C invalid read at offset 0x20" in s_inv
    assert "0x00000002" in s_inv

    s_flt = section("DELAY_AND_FAULT", "RESET_STATE")
    assert "STUCK" in s_flt

    s_rst = section("RESET_STATE")
    assert "I2C en=False prer=0x0000 state=IDLE sr=0x00 starts=0 rep_starts=0 stops=0 tx_bytes=0 rx_bytes=0 acks=0 nacks=0 txns=0 faults=0 invalid=0 last_addr=0x00 addrs=[none]" in s_rst


def test_app002_sensor_qualification_renode(tmp_path: Path):
    """End-to-end APP_002 qualification in Renode with independent I2C0 & virtual sensor evidence."""
    _require_renode()
    if not shutil.which("cmake") or not shutil.which("ninja") or not shutil.which("clang"):
        pytest.skip("cmake/ninja/clang required for APP_002 build")

    elf_path = _build_app002_elf(tmp_path / "build_app002")
    manifest = {
        "target_name": "riscv32_aries_v3_sensor_test",
        "runner_type": "renode",
        "arch": "riscv32",
        "run_config": {
            "machine": "aries_v3",
            "serial": ["uart0"],
        },
        "artifacts": {
            "boot_artifact": str(elf_path),
        },
    }
    manifest_path = tmp_path / "run-manifest.json"
    manifest_path.write_text(json.dumps(manifest), encoding="utf-8")

    rc = run_renode(manifest_path, timeout_sec=25)
    assert rc == 0

    evidence_path = REPO_ROOT / "build" / "evidence" / "riscv32_aries_v3_sensor_test_evidence.json"
    evidence = json.loads(evidence_path.read_text(encoding="utf-8"))
    assert evidence["runtime_result"] == "PASS"
    assert "SRC=HW_I2C" in evidence["observed_required_markers"]
    i2c_state = evidence.get("i2c_final_state", "")
    sensor_state = evidence.get("sensor_final_state", "")
    assert "en=True" in i2c_state
    assert "prer=0x00C7" in i2c_state
    assert "faults=0" in i2c_state
    assert "addrs=[0x44]" in i2c_state
    assert "present=True" in sensor_state


def test_app002_fault_and_recovery_renode(tmp_path: Path):
    """Verify APP_002 reports explicit fault when sensor is absent/NACKed, stays responsive, and recovers when restored."""
    renode_bin = _require_renode()
    if not shutil.which("cmake") or not shutil.which("ninja") or not shutil.which("clang"):
        pytest.skip("cmake/ninja/clang required for APP_002 fault/recovery test")

    elf_path = _build_app002_elf(tmp_path / "build_app002_fault")
    thejas_cs = (REPO_ROOT / "delivery/targets/renode/Thejas32Peripherals.cs").resolve()
    aries_repl = (REPO_ROOT / "delivery/targets/renode/aries_v3.repl").resolve()
    port = find_free_port()

    resc = tmp_path / "fault_recovery.resc"
    resc.write_text(
        "\n".join([
            "using sysbus",
            "mach create",
            f"include @{thejas_cs}",
            f"machine LoadPlatformDescription @{aries_repl}",
            "sysbus.i2c0 SetDevicePresent 0x44 false",
            f"sysbus LoadELF @{elf_path}",
            f'emulation CreateServerSocketTerminal {port} "guest_uart_term"',
            "connector Connect sysbus.uart0 guest_uart_term",
        ]) + "\n",
        encoding="utf-8",
    )

    proc = subprocess.Popen(
        [str(renode_bin), "--plain", "--disable-gui", "--console", str(resc)],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        bufsize=1,
    )
    uart_lines: list[str] = []
    sock = None
    try:
        deadline = time.time() + 10.0
        while time.time() < deadline:
            try:
                sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                sock.connect(("127.0.0.1", port))
                sock.settimeout(1.0)
                break
            except OSError:
                time.sleep(0.2)
        assert sock is not None

        def reader():
            buf = ""
            while True:
                try:
                    data = sock.recv(1024)
                    if not data:
                        break
                    buf += data.decode("latin1", errors="replace")
                    while "\n" in buf:
                        line, buf = buf.split("\n", 1)
                        uart_lines.append(line)
                except OSError:
                    break

        t = threading.Thread(target=reader, daemon=True)
        t.start()
        assert proc.stdin is not None
        proc.stdin.write("start\n")
        proc.stdin.flush()

        # Wait until at least one fault telemetry line is emitted, then restore sensor presence for recovery
        fault_seen = False
        wait_end = time.time() + 10.0
        while time.time() < wait_end:
            if any("SRC=SIM_FIXTURE(I2C_UNAVAILABLE)" in l for l in uart_lines):
                fault_seen = True
                break
            time.sleep(0.05)
        assert fault_seen, f"Expected fault telemetry, got: {uart_lines}"

        # Restore sensor presence and wait for recovery + completion
        proc.stdin.write("sysbus.i2c0 SetDevicePresent 0x44 true\n")
        proc.stdin.flush()

        wait_end = time.time() + 10.0
        while time.time() < wait_end:
            if any("SCENARIO_COMPLETE: PASS" in l for l in uart_lines):
                break
            time.sleep(0.05)

        joined = "\n".join(uart_lines)
        assert "SRC=SIM_FIXTURE(I2C_UNAVAILABLE)" in joined
        assert "SRC=HW_I2C temp_x10=253 hum_x10=460" in joined
        assert "SCENARIO_COMPLETE: PASS" in joined
    finally:
        if sock:
            sock.close()
        if proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=3)


def test_app002_fallback_only_fails_qualification(tmp_path: Path):
    """Negative test: forcing fallback-only path (suppressing genuine peripheral acquisition) must FAIL qualification."""
    _require_renode()
    if not shutil.which("cmake") or not shutil.which("ninja") or not shutil.which("clang"):
        pytest.skip("cmake/ninja/clang required for negative APP_002 build")

    build_dir = tmp_path / "build_app002_neg"
    elf_path = _build_app002_elf(build_dir)

    orig_src = (REPO_ROOT / "experience/apps/aries_v3/app02_sensor_monitor.c").read_text(encoding="utf-8")
    assert "int rc = thejas32_i2c_read(THEJAS32_I2C0_BASE, 0x44U, raw, 4U);" in orig_src
    neg_src = tmp_path / "app02_fallback_only.c"
    neg_src.write_text(
        orig_src.replace(
            "int rc = thejas32_i2c_read(THEJAS32_I2C0_BASE, 0x44U, raw, 4U);",
            "int rc = -1; /* suppressed peripheral read for negative test */",
        ),
        encoding="utf-8",
    )

    obj_matches = list(build_dir.rglob("app02_sensor_monitor.c.obj"))
    assert len(obj_matches) == 1, f"Expected 1 app02_sensor_monitor.c.obj, found {obj_matches}"
    subprocess.run(
        [
            "clang",
            "--target=riscv32-unknown-none-elf",
            "-march=rv32im_zicsr",
            "-mabi=ilp32",
            "-ffreestanding",
            "-fno-builtin",
            "-fno-stack-protector",
            "-O2",
            "-I",
            str(REPO_ROOT / "core/kernel/include"),
            "-I",
            str(REPO_ROOT / "core/drivers/thejas32"),
            "-I",
            str(REPO_ROOT / "experience/apps/aries_v3"),
            "-c",
            str(neg_src),
            "-o",
            str(obj_matches[0]),
        ],
        check=True,
        cwd=str(REPO_ROOT),
    )
    elf_path.unlink()
    cmds_out = subprocess.check_output(
        ["ninja", "-C", str(build_dir), "-t", "commands", "kernel/kernel.elf"],
        text=True,
    )
    link_cmd = cmds_out.strip().splitlines()[-1]
    subprocess.run(link_cmd, shell=True, check=True, cwd=str(build_dir))
    assert elf_path.is_file()

    manifest = {
        "target_name": "riscv32_aries_v3_sensor_neg_test",
        "runner_type": "renode",
        "arch": "riscv32",
        "run_config": {
            "machine": "aries_v3",
            "serial": ["uart0"],
        },
        "artifacts": {
            "boot_artifact": str(elf_path),
        },
    }
    manifest_path = tmp_path / "run-manifest-neg.json"
    manifest_path.write_text(json.dumps(manifest), encoding="utf-8")

    rc = run_renode(manifest_path, timeout_sec=12)
    assert rc != 0

    evidence_path = REPO_ROOT / "build" / "evidence" / "riscv32_aries_v3_sensor_neg_test_evidence.json"
    evidence = json.loads(evidence_path.read_text(encoding="utf-8"))
    assert evidence["runtime_result"] == "FAIL"
