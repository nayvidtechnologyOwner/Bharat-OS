"""Automated Renode regression & safe-state qualification tests for THEJAS32 PWM."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
from pathlib import Path

import pytest

from tools.runners.runner_renode import find_renode_executable, run_renode

REPO_ROOT = Path(__file__).resolve().parent.parent.parent.parent


def _require_renode() -> Path:
    renode_bin = find_renode_executable()
    if not renode_bin:
        pytest.skip("Renode executable not found on host; skipping Renode PWM tests")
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


def test_thejas32_pwm_renode_registers_and_isolation(tmp_path: Path):
    """Verify Thejas32Pwm initial state, R/W, 40% duty, multi-channel isolation, invalid access, and reset."""
    renode_bin = _require_renode()
    thejas_cs = (REPO_ROOT / "delivery/targets/renode/Thejas32Peripherals.cs").resolve()
    aries_repl = (REPO_ROOT / "delivery/targets/renode/aries_v3.repl").resolve()

    commands = [
        "using sysbus",
        "mach create",
        f"include @{thejas_cs}",
        f"machine LoadPlatformDescription @{aries_repl}",
        # 1. Initial disabled state
        "echo '=== INITIAL_STATE ==='",
        "sysbus ReadDoubleWord 0x10400000",
        "sysbus.pwm IsChannelEnabled 0",
        "sysbus.pwm IsChannelOutputActive 0",
        # 2. Control, Period, Duty writes & 40% duty readback on ch0
        "echo '=== CH0_CONFIG_40PCT ==='",
        "sysbus WriteDoubleWord 0x10400004 10000",
        "sysbus WriteDoubleWord 0x10400008 4000",
        "sysbus WriteDoubleWord 0x10400000 1",
        "sysbus ReadDoubleWord 0x10400000",
        "sysbus ReadDoubleWord 0x10400004",
        "sysbus ReadDoubleWord 0x10400008",
        "sysbus.pwm IsChannelEnabled 0",
        "sysbus.pwm IsChannelOutputActive 0",
        "sysbus.pwm GetChannelDutyPercent 0",
        # 3. Multiple-channel isolation: configure ch3, verify ch0 & ch1 unaffected
        "echo '=== MULTI_CHANNEL_ISOLATION ==='",
        "sysbus WriteDoubleWord 0x10400034 5000",
        "sysbus WriteDoubleWord 0x10400038 1000",
        "sysbus WriteDoubleWord 0x10400030 1",
        "sysbus.pwm DumpChannelState 0",
        "sysbus.pwm DumpChannelState 1",
        "sysbus.pwm DumpChannelState 3",
        # 4. Invalid channel (ch8 @ +0x80) and reserved register (+0x0C)
        "echo '=== INVALID_ACCESS ==='",
        "sysbus WriteDoubleWord 0x10400080 0xDEADBEEF",
        "sysbus ReadDoubleWord 0x10400080",
        "sysbus WriteDoubleWord 0x1040000C 0xCAFEBABE",
        "sysbus ReadDoubleWord 0x1040000C",
        "sysbus.pwm InvalidAccessCount",
        # 5. Disable ch0
        "echo '=== DISABLE_CH0 ==='",
        "sysbus WriteDoubleWord 0x10400000 0",
        "sysbus.pwm IsChannelEnabled 0",
        "sysbus.pwm IsChannelOutputActive 0",
        "sysbus.pwm IsChannelEnabled 3",
        # 6. Reset behavior
        "echo '=== RESET_STATE ==='",
        "sysbus.pwm Reset",
        "sysbus.pwm DumpState",
        "sysbus.pwm IsChannelEnabled 0",
        "sysbus.pwm IsChannelEnabled 3",
    ]

    output = _run_renode_monitor_script(renode_bin, commands)

    def section(name: str, next_name: str | None = None) -> str:
        start = output.index(f"=== {name} ===")
        end = output.index(f"=== {next_name} ===") if next_name else len(output)
        return output[start:end]

    s_init = section("INITIAL_STATE", "CH0_CONFIG_40PCT")
    assert "0x00000000" in s_init
    assert "False" in s_init

    s_cfg = section("CH0_CONFIG_40PCT", "MULTI_CHANNEL_ISOLATION")
    assert "0x00000001" in s_cfg
    assert "0x00002710" in s_cfg  # 10000
    assert "0x00000FA0" in s_cfg  # 4000
    assert "True" in s_cfg
    assert "40" in s_cfg

    s_iso = section("MULTI_CHANNEL_ISOLATION", "INVALID_ACCESS")
    assert "ch0: ctrl=0x1 enabled=True output_active=True period=10000 duty=4000 duty_pct=40%" in s_iso
    assert "ch1: ctrl=0x0 enabled=False output_active=False period=0 duty=0 duty_pct=0%" in s_iso
    assert "ch3: ctrl=0x1 enabled=True output_active=True period=5000 duty=1000 duty_pct=20%" in s_iso

    s_inv = section("INVALID_ACCESS", "DISABLE_CH0")
    assert "PWM invalid write at offset 0x80 val=0xDEADBEEF" in s_inv
    assert "PWM invalid read at offset 0x80" in s_inv
    assert "PWM invalid register write ch0 offset 0xC val=0xCAFEBABE" in s_inv
    assert "PWM invalid register read ch0 offset 0xC" in s_inv
    assert "0x00000004" in s_inv  # 4 invalid accesses (2 writes + 2 reads)

    s_dis = section("DISABLE_CH0", "RESET_STATE")
    assert "False" in s_dis
    assert "True" in s_dis  # ch3 remains enabled

    s_rst = section("RESET_STATE")
    assert "PWM total_writes=0 invalid_accesses=0" in s_rst
    assert "ch0:" not in s_rst
    assert "ch3:" not in s_rst
    assert "False" in s_rst


def _build_app004_elf(build_dir: Path, extra_c_flags: str = "") -> Path:
    """Configure and build RV32IM kernel.elf for APP_004 in build_dir."""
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
        "-DBHARAT_ARIES_APP=APP_004",
        "-DCMAKE_BUILD_TYPE=Release",
    ]
    if extra_c_flags:
        cmake_args.append(f"-DCMAKE_C_FLAGS={extra_c_flags}")
    subprocess.run(cmake_args, check=True, cwd=str(REPO_ROOT))
    subprocess.run(
        ["cmake", "--build", str(build_dir), "--target", "kernel.elf", f"-j{os.cpu_count() or 2}"],
        check=True,
        cwd=str(REPO_ROOT),
    )
    elf_path = build_dir / "kernel" / "kernel.elf"
    assert elf_path.is_file()
    return elf_path


def test_app004_robotics_safe_state_renode(tmp_path: Path):
    """End-to-end APP_004 qualification in Renode with independent PWM peripheral evidence."""
    _require_renode()
    if not shutil.which("cmake") or not shutil.which("ninja") or not shutil.which("clang"):
        pytest.skip("cmake/ninja/clang required for APP_004 build")

    elf_path = _build_app004_elf(tmp_path / "build_app004")
    manifest = {
        "target_name": "riscv32_aries_v3_robotics_test",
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

    evidence_path = REPO_ROOT / "build" / "evidence" / "riscv32_aries_v3_robotics_test_evidence.json"
    evidence = json.loads(evidence_path.read_text(encoding="utf-8"))
    assert evidence["runtime_result"] == "PASS"
    pwm_state = evidence.get("pwm_final_state", "")
    assert "ch0: ctrl=0x0 enabled=False output_active=False period=10000 duty=4000 duty_pct=40% en_cnt=1 dis_cnt=1" in pwm_state


def test_app004_missing_pwm_disable_fails_qualification(tmp_path: Path):
    """Negative test: removing thejas32_pwm_disable() must fail Renode qualification."""
    _require_renode()
    if not shutil.which("cmake") or not shutil.which("ninja") or not shutil.which("clang"):
        pytest.skip("cmake/ninja/clang required for negative APP_004 build")

    build_dir = tmp_path / "build_app004_neg"
    elf_path = _build_app004_elf(build_dir)

    # Create a modified copy of app04_robotics.c in tmp_path without thejas32_pwm_disable(0U)
    orig_src = (REPO_ROOT / "experience/apps/aries_v3/app04_robotics.c").read_text(encoding="utf-8")
    assert "thejas32_pwm_disable(0U);" in orig_src
    neg_src = tmp_path / "app04_no_disable.c"
    neg_src.write_text(
        orig_src.replace("thejas32_pwm_disable(0U);", "/* removed for negative test */"),
        encoding="utf-8",
    )

    obj_matches = list(build_dir.rglob("app04_robotics.c.obj"))
    assert len(obj_matches) == 1, f"Expected 1 app04_robotics.c.obj, found {obj_matches}"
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
    # Relink kernel.elf directly using ninja's recorded link command so ninja does not overwrite app04_robotics.c.obj
    elf_path.unlink()
    cmds_out = subprocess.check_output(
        ["ninja", "-C", str(build_dir), "-t", "commands", "kernel/kernel.elf"],
        text=True,
    )
    link_cmd = cmds_out.strip().splitlines()[-1]
    subprocess.run(link_cmd, shell=True, check=True, cwd=str(build_dir))
    assert elf_path.is_file()

    manifest = {
        "target_name": "riscv32_aries_v3_robotics_neg_test",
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

    evidence_path = REPO_ROOT / "build" / "evidence" / "riscv32_aries_v3_robotics_neg_test_evidence.json"
    evidence = json.loads(evidence_path.read_text(encoding="utf-8"))
    assert evidence["runtime_result"] == "FAIL"
