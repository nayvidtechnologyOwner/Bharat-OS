#!/usr/bin/env python3
"""Deterministic freestanding compile, link and static-gate fixtures.

Runs real compiler/linker jobs with repository-approved freestanding flags
(``-ffreestanding -fno-builtin -Wall -Wextra -Werror=implicit-function-declaration``).
Unsupported toolchains, such as missing 32-bit multilib, are reported as
SKIPPED or BLOCKED instead of PASS.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

TOOL_NAME = "run_freestanding_fixtures"
SCHEMA_VERSION = 1
REPO_ROOT = Path(__file__).resolve().parents[2]
FIXTURE_DIR = Path(__file__).resolve().parent / "fixtures" / "freestanding"

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_freestanding_deps as static_checker  # noqa: E402
import audit_native_artifacts as artifact_audit  # noqa: E402

FREESTANDING_FLAGS = [
    "-ffreestanding",
    "-fno-builtin",
    "-Wall",
    "-Wextra",
    "-Werror=implicit-function-declaration",
]


def find_compiler() -> str | None:
    for candidate in ("gcc", "cc", "clang"):
        found = shutil.which(candidate)
        if found:
            return found
    return None


def run_command(command: list[str], cwd: Path | None = None) -> subprocess.CompletedProcess[str]:
    return subprocess.run(command, cwd=cwd, text=True, capture_output=True, check=False)


def compile_object(compiler: str, source: Path, output: Path, include_dirs: list[Path] | None = None,
                   extra: list[str] | None = None, trace: bool = False) -> subprocess.CompletedProcess[str]:
    command = [compiler, *FREESTANDING_FLAGS]
    for include in include_dirs or []:
        command.extend(["-I", str(include)])
    if extra:
        command.extend(extra)
    if trace:
        command.append("-H")
    command.extend(["-c", str(source), "-o", str(output)])
    return run_command(command)


def link_freestanding(compiler: str, objects: list[Path], output: Path, extra: list[str] | None = None) -> subprocess.CompletedProcess[str]:
    command = [
        compiler,
        "-nostdlib",
        "-nodefaultlibs",
        "-no-pie",
        "-Wl,-e,_start",
        "-Wl,--build-id=none",
        *(extra or []),
        *[str(obj) for obj in objects],
        "-o",
        str(output),
    ]
    return run_command(command)


def link_hosted(compiler: str, sources: list[Path], output: Path) -> subprocess.CompletedProcess[str]:
    command = [compiler, *FREESTANDING_FLAGS[:2], "-Werror=implicit-function-declaration",
               *[str(source) for source in sources], "-o", str(output)]
    return run_command(command)


def _make_temp_repo(prefix: str) -> tuple[tempfile.TemporaryDirectory, Path]:
    tmp = tempfile.TemporaryDirectory(prefix=prefix)
    root = Path(tmp.name)
    for directory in (
        "core/kernel/src",
        "core/services",
        "core/arch/arm/arm32",
        "core/lib/bharatlibc/include/standard",
    ):
        (root / directory).mkdir(parents=True, exist_ok=True)
    # Copy the real policy baseline-independent files into the synthetic tree.
    for header in ("string.h", "stdlib.h", "stdio.h"):
        source = REPO_ROOT / "core/lib/bharatlibc/include/standard" / header
        if source.exists():
            shutil.copy2(source, root / "core/lib/bharatlibc/include/standard" / header)
    return tmp, root


def _static_check(root: Path, changed: list[str] | None = None, **kwargs) -> dict:
    policy = REPO_ROOT / static_checker.DEFAULT_POLICY
    report, _, _ = static_checker.run_check(
        root,
        policy,
        no_baseline=True,
        changed_files=changed,
        **kwargs,
    )
    return report


def _fixture_result(fid: str, name: str, status: str, detail: str) -> dict:
    return {"id": fid, "name": name, "status": status, "detail": detail}


def run_fixtures(compiler: str | None = None) -> dict:
    compiler = compiler or find_compiler()
    results: list[dict] = []
    if compiler is None:
        return {
            "tool": TOOL_NAME,
            "schema_version": SCHEMA_VERSION,
            "status": "BLOCKED",
            "compiler": None,
            "fixtures": [],
            "blocked_reason": "No native GCC or Clang compiler was found on PATH",
        }

    with tempfile.TemporaryDirectory(prefix="bh-freestanding-fixtures-") as work_dir_text:
        work = Path(work_dir_text)
        runtime_include = REPO_ROOT / "core/lib/runtime/include"

        # 1. Valid freestanding compilation.
        obj = work / "valid_basic.o"
        proc = compile_object(compiler, FIXTURE_DIR / "valid_basic.c", obj)
        if proc.returncode == 0 and obj.exists():
            results.append(_fixture_result("01", "valid freestanding compilation", "PASS", "compiled with -ffreestanding -fno-builtin"))
        else:
            results.append(_fixture_result("01", "valid freestanding compilation", "FAIL", (proc.stderr or proc.stdout).strip()))

        # 2. Valid link against approved runtime implementations.
        impl_obj = work / "runtime_impl.o"
        call_obj = work / "runtime_call.o"
        first = compile_object(compiler, FIXTURE_DIR / "runtime_impl.c", impl_obj)
        second = compile_object(compiler, FIXTURE_DIR / "runtime_call.c", call_obj, [runtime_include])
        linked = link_freestanding(compiler, [impl_obj, call_obj], work / "runtime_ok.elf")
        if first.returncode == 0 and second.returncode == 0 and linked.returncode == 0:
            audit_report, audit_code = artifact_audit.run_audit(
                [str(work / "runtime_ok.elf")],
                policy_path=REPO_ROOT / static_checker.DEFAULT_POLICY,
                target_layer="services",
            )
            if audit_code == 0 and audit_report["status"] == "PASS":
                results.append(_fixture_result("02", "valid link against approved runtime implementations", "PASS", "compiled, linked and audited"))
            else:
                results.append(_fixture_result("02", "valid link against approved runtime implementations", "FAIL", f"artifact audit: {audit_report['status']}"))
        else:
            results.append(_fixture_result("02", "valid link against approved runtime implementations", "FAIL",
                                           (second.stderr or linked.stderr or first.stderr or proc.stderr).strip()))

        # 3. Accidental host libc header dependency.
        tmp, root = _make_temp_repo("bh-fx03-")
        try:
            target = root / "core/kernel/src/host_dep.c"
            shutil.copy2(FIXTURE_DIR / "host_header_dependency.c", target)
            report = _static_check(root)
            rules = {item["rule"] for item in report["findings"]}
            if "hosted-header" in rules:
                results.append(_fixture_result("03", "accidental host libc header dependency", "PASS", "static gate reports hosted-header"))
            else:
                results.append(_fixture_result("03", "accidental host libc header dependency", "FAIL", "static gate did not report hosted-header"))
        finally:
            tmp.cleanup()

        # 4. Unauthorized kernel-private include.
        tmp, root = _make_temp_repo("bh-fx04-")
        try:
            target = root / "core/services/private_dep.c"
            shutil.copy2(FIXTURE_DIR / "kernel_private_include.c", target)
            report = _static_check(root)
            rules = {item["rule"] for item in report["findings"]}
            if "kernel-private-include" in rules:
                results.append(_fixture_result("04", "unauthorized kernel-private include", "PASS", "static gate reports kernel-private-include"))
            else:
                results.append(_fixture_result("04", "unauthorized kernel-private include", "FAIL", "static gate did not report kernel-private-include"))
        finally:
            tmp.cleanup()

        # 5. Missing memcpy implementation at the link boundary.
        missing_obj = work / "missing_memcpy.o"
        compiled = compile_object(compiler, FIXTURE_DIR / "missing_memcpy.c", missing_obj)
        failed_link = link_freestanding(compiler, [missing_obj], work / "missing_memcpy.elf")
        loose_report, loose_code = artifact_audit.run_audit(
            [str(missing_obj)], policy_path=REPO_ROOT / static_checker.DEFAULT_POLICY, target_layer="services"
        )
        link_report, link_code = artifact_audit.run_audit(
            [], policy_path=REPO_ROOT / static_checker.DEFAULT_POLICY,
            link_groups=[artifact_audit.Boundary("missing_memcpy", "link", [missing_obj], layer="services", evaluated=True)],
        )
        if (compiled.returncode == 0 and failed_link.returncode != 0
                and loose_code == 0 and "memcpy" in " ".join(loose_report["boundaries"][0]["undefined_symbols"])
                and link_code == 1
                and any(v["rule"] == "missing-runtime-symbol" for v in link_report["violations"])):
            results.append(_fixture_result("05", "missing memcpy implementation", "PASS", "freestanding link fails; loose object is inventory-only; link boundary reports missing-runtime-symbol"))
        else:
            results.append(_fixture_result("05", "missing memcpy implementation", "FAIL", "link or artifact audit did not detect missing memcpy as expected"))

        # 6. Duplicate strong memset definitions.
        dup_a = work / "dup_memset_a.o"
        dup_b = work / "dup_memset_b.o"
        ca = compile_object(compiler, FIXTURE_DIR / "dup_memset_a.c", dup_a)
        cb = compile_object(compiler, FIXTURE_DIR / "dup_memset_b.c", dup_b)
        dup_link = link_freestanding(compiler, [dup_a, dup_b], work / "dup_memset.elf")
        dup_report, dup_code = artifact_audit.run_audit(
            [], policy_path=REPO_ROOT / static_checker.DEFAULT_POLICY,
            link_groups=[artifact_audit.Boundary("duplicate_memset", "link", [dup_a, dup_b], layer="services", evaluated=True)],
        )
        if (ca.returncode == 0 and cb.returncode == 0 and dup_link.returncode != 0 and dup_code == 1
                and any(v["rule"] == "duplicate-strong-symbol" for v in dup_report["violations"])):
            results.append(_fixture_result("06", "duplicate strong memset definitions", "PASS", "link fails; artifact audit reports duplicate-strong-symbol"))
        else:
            results.append(_fixture_result("06", "duplicate strong memset definitions", "FAIL", "duplicate strong memset was not detected"))

        # 7. Unauthorized weak fallback.
        weak_obj = work / "weak_fallback.o"
        cw = compile_object(compiler, FIXTURE_DIR / "weak_fallback.c", weak_obj)
        weak_audit, weak_code = artifact_audit.run_audit(
            [str(weak_obj)], policy_path=REPO_ROOT / static_checker.DEFAULT_POLICY, target_layer="services"
        )
        tmp, root = _make_temp_repo("bh-fx07-")
        try:
            target = root / "core/services/weak_fallback.c"
            shutil.copy2(FIXTURE_DIR / "weak_fallback.c", target)
            report = _static_check(root)
            rules = {item["rule"] for item in report["findings"]}
        finally:
            tmp.cleanup()
        if (cw.returncode == 0 and weak_code == 1
                and any(v["rule"] == "unexpected-weak-fallback" for v in weak_audit["violations"])
                and "unauthorized-weak-fallback" in rules):
            results.append(_fixture_result("07", "unauthorized weak fallback", "PASS", "static gate and artifact audit reject weak memset"))
        else:
            results.append(_fixture_result("07", "unauthorized weak fallback", "FAIL", "unauthorized weak fallback was not detected"))

        # 8. Header shadowing with compiler evidence.
        tmp, root = _make_temp_repo("bh-fx08-")
        try:
            shadow_dir = root / "core/services/shadow"
            shadow_dir.mkdir(parents=True, exist_ok=True)
            shutil.copy2(FIXTURE_DIR / "shadow/string.h", shadow_dir / "string.h")
            consumer = root / "core/services/consumer.c"
            shutil.copy2(FIXTURE_DIR / "shadow_consumer.c", consumer)
            trace_obj = root / "consumer.o"
            trace_proc = compile_object(compiler, consumer, trace_obj, [shadow_dir], trace=True)
            compile_commands = root / "compile_commands.json"
            compile_commands.write_text(json.dumps([{
                "directory": str(root),
                "file": str(consumer),
                "command": f"{compiler} -ffreestanding -fno-builtin -I {shadow_dir} -c {consumer}",
                "output": "consumer.o",
            }]), encoding="utf-8")
            report = _static_check(root, compile_commands=[compile_commands])
            trace_file = root / "trace.txt"
            trace_file.write_text(trace_proc.stderr, encoding="utf-8")
            trace_report = _static_check(
                root,
                include_traces=[trace_file],
                trace_source="core/services/consumer.c",
                trace_base_dir=root,
            )
            rules = {item["rule"] for item in report["findings"]}
            trace_rules = {item["rule"] for item in trace_report["findings"]}
            if trace_proc.returncode == 0 and "header-shadowing" in rules and "header-shadowing" in trace_rules:
                results.append(_fixture_result("08", "header shadowing", "PASS", "compile_commands and -H trace both report header-shadowing"))
            else:
                results.append(_fixture_result("08", "header shadowing", "FAIL",
                                               f"compile_commands={sorted(rules)} trace={sorted(trace_rules)}"))
        finally:
            tmp.cleanup()

        # 9. Hosted-only test passes while freestanding linking fails.
        hosted_exe = work / "hosted_only.elf"
        hosted = link_hosted(compiler, [FIXTURE_DIR / "host_header_dependency.c"], hosted_exe)
        hosted_run = run_command([str(hosted_exe)]) if hosted.returncode == 0 else None
        host_obj = work / "hosted_only.o"
        host_compile = compile_object(compiler, FIXTURE_DIR / "host_header_dependency.c", host_obj)
        freestanding_link = link_freestanding(compiler, [host_obj], work / "hosted_only_freestanding.elf")
        link_audit, link_audit_code = artifact_audit.run_audit(
            [], policy_path=REPO_ROOT / static_checker.DEFAULT_POLICY,
            link_groups=[artifact_audit.Boundary("hosted_only", "link", [host_obj], layer="services", evaluated=True)],
        )
        if (hosted.returncode == 0 and hosted_run is not None and hosted_run.returncode == 0
                and host_compile.returncode == 0 and freestanding_link.returncode != 0
                and link_audit_code == 1
                and any(v["rule"] == "missing-runtime-symbol" for v in link_audit["violations"])):
            results.append(_fixture_result("09", "hosted-only pass cannot hide freestanding link failure", "PASS",
                                           "hosted executable passes; freestanding link and audit fail on missing strlen"))
        else:
            results.append(_fixture_result("09", "hosted-only pass cannot hide freestanding link failure", "FAIL",
                                           "hosted pass or freestanding failure was not reproduced"))

        # 10. Missing compiler-generated runtime helper on a 32-bit target.
        helper_obj = work / "compiler_helper_32.o"
        helper_start = work / "compiler_helper_32_start.o"
        probe = compile_object(compiler, FIXTURE_DIR / "compiler_helper_32.c", helper_obj, extra=["-m32", "-O2"])
        if probe.returncode != 0:
            results.append(_fixture_result("10", "missing compiler-generated runtime helper (32-bit)", "SKIPPED",
                                           "32-bit compile support or multilib is unavailable: " + (probe.stderr or probe.stdout).strip().splitlines()[0]))
        else:
            start_compile = compile_object(compiler, FIXTURE_DIR / "compiler_helper_32_start.c", helper_start, extra=["-m32", "-O2"])
            helper_link = link_freestanding(compiler, [helper_obj, helper_start], work / "helper32.elf", extra=["-m32"])
            helper_audit, helper_code = artifact_audit.run_audit(
                [], policy_path=REPO_ROOT / static_checker.DEFAULT_POLICY,
                link_groups=[artifact_audit.Boundary("helper32", "link", [helper_obj, helper_start], layer="services", arch="i386", evaluated=True)],
            )
            if (start_compile.returncode == 0 and helper_link.returncode != 0 and helper_code == 1
                    and any(v["rule"] == "missing-compiler-helper" for v in helper_audit["violations"])):
                results.append(_fixture_result("10", "missing compiler-generated runtime helper (32-bit)", "PASS",
                                               "32-bit link fails; artifact audit reports missing-compiler-helper"))
            else:
                results.append(_fixture_result("10", "missing compiler-generated runtime helper (32-bit)", "FAIL",
                                               "missing 32-bit compiler helper was not reproduced"))

        # 11. Legitimate architecture-specific implementation.
        arch_obj = work / "arch_memops_fixture.o"
        arch_compile = compile_object(compiler, FIXTURE_DIR / "arch_memops_fixture.c", arch_obj)
        tmp, root = _make_temp_repo("bh-fx11-")
        try:
            target = root / "core/arch/arm/arm32/memops_fixture.c"
            shutil.copy2(FIXTURE_DIR / "arch_memops_fixture.c", target)
            report = _static_check(root)
            if arch_compile.returncode == 0 and not report["findings"]:
                results.append(_fixture_result("11", "legitimate architecture-specific implementation", "PASS",
                                               "compiled freestanding and accepted by ownership policy"))
            else:
                results.append(_fixture_result("11", "legitimate architecture-specific implementation", "FAIL",
                                               f"arch fixture rejected: {[f['rule'] for f in report['findings']]}"))
        finally:
            tmp.cleanup()

        # 12. Legitimate independent executable definitions.
        exec_a_obj = work / "exec_a.o"
        exec_b_obj = work / "exec_b.o"
        ea = compile_object(compiler, FIXTURE_DIR / "exec_a.c", exec_a_obj)
        eb = compile_object(compiler, FIXTURE_DIR / "exec_b.c", exec_b_obj)
        link_a = link_freestanding(compiler, [exec_a_obj], work / "exec_a.elf")
        link_b = link_freestanding(compiler, [exec_b_obj], work / "exec_b.elf")
        independent, independent_code = artifact_audit.run_audit(
            [str(work / "exec_a.elf"), str(work / "exec_b.elf")],
            policy_path=REPO_ROOT / static_checker.DEFAULT_POLICY,
            independent_boundaries=True,
        )
        if (ea.returncode == 0 and eb.returncode == 0 and link_a.returncode == 0 and link_b.returncode == 0
                and independent_code == 0 and independent["status"] == "PASS"):
            results.append(_fixture_result("12", "legitimate independent executable definitions", "PASS",
                                           "two independent ELF executables define memset separately and audit cleanly"))
        else:
            results.append(_fixture_result("12", "legitimate independent executable definitions", "FAIL",
                                           "independent executables were rejected as duplicates"))

    failed = [item for item in results if item["status"] == "FAIL"]
    skipped = [item for item in results if item["status"] == "SKIPPED"]
    status = "FAIL" if failed else "PASS"
    return {
        "tool": TOOL_NAME,
        "schema_version": SCHEMA_VERSION,
        "status": status,
        "compiler": compiler,
        "fixtures": results,
        "passed": len([item for item in results if item["status"] == "PASS"]),
        "failed": len(failed),
        "skipped": len(skipped),
    }


def format_text(report: dict) -> str:
    lines = [
        "Freestanding Compile/Link Regression Fixtures (BH-BUILD-P0-009)",
        f"Status: {report['status']}",
        f"Compiler: {report.get('compiler')}",
    ]
    if report.get("blocked_reason"):
        lines.append(f"[BLOCKED] {report['blocked_reason']}")
    for item in report.get("fixtures", []):
        lines.append(f"[{item['status']}] {item['id']} {item['name']}: {item['detail']}")
    return "\n".join(lines) + "\n"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default=None)
    parser.add_argument("--format", choices=["text", "json"], default="text")
    parser.add_argument("--strict", action="store_true", help="Fail when a fixture is SKIPPED")
    args = parser.parse_args(argv)
    report = run_fixtures(args.compiler)
    if args.format == "json":
        print(json.dumps(report, indent=2, sort_keys=True, ensure_ascii=True))
    else:
        sys.stdout.write(format_text(report))
    if report["status"] == "BLOCKED":
        return 2
    if report["status"] == "FAIL":
        return 1
    if args.strict and report.get("skipped", 0):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
