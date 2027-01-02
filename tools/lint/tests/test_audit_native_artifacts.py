#!/usr/bin/env python3
"""Unit and regression tests for the native artifact/symbol auditor."""

from __future__ import annotations

import importlib.util
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

REPO_ROOT = Path(__file__).resolve().parents[3]
AUDIT_PATH = Path(__file__).resolve().parents[1] / "audit_native_artifacts.py"
POLICY_PATH = REPO_ROOT / "tools/lint/policies/freestanding_runtime_ownership.json"

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
SPEC = importlib.util.spec_from_file_location("audit_native_artifacts", AUDIT_PATH)
assert SPEC is not None and SPEC.loader is not None
AUDIT = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = AUDIT
SPEC.loader.exec_module(AUDIT)

GCC = shutil.which("gcc") or shutil.which("cc") or shutil.which("clang")


class ParserTests(unittest.TestCase):
    def test_parse_nm_posix_output(self) -> None:
        text = (
            "a.o: memcpy T 0 10\n"
            "a.o: memset W 10 20\n"
            "lib.a[member.o]: strlen U\n"
            "lib.a[member.o]: weak_ref w\n"
            "a.o: no symbols\n"
        )
        entries = AUDIT.parse_nm_output(text, "a.o")
        kinds = {(entry.symbol, entry.kind, entry.member) for entry in entries}
        self.assertIn(("memcpy", "strong", ""), kinds)
        self.assertIn(("memset", "weak", ""), kinds)
        self.assertIn(("strlen", "undefined", "member.o"), kinds)
        self.assertIn(("weak_ref", "weak-undefined", "member.o"), kinds)

    def test_parse_nm_malformed_output_raises(self) -> None:
        with self.assertRaises(AUDIT.ToolOutputError):
            AUDIT.parse_nm_output("this is not nm output\n", "a.o")
        with self.assertRaises(AUDIT.ToolOutputError):
            AUDIT.parse_nm_output("a.o: bad symbol name! T 0 1\n", "a.o")

    def test_parse_nm_windows_and_spaces_in_paths(self) -> None:
        text = "C:\\build dir\\a file.o: memcpy T 0 10\n"
        entries = AUDIT.parse_nm_output(text, "a file.o")
        self.assertEqual(entries[0].symbol, "memcpy")
        self.assertEqual(entries[0].label, "c:/build dir/a file.o")

    def test_parse_readelf_header_and_malformed(self) -> None:
        text = "  Class:                             ELF32\n  Type:                              DYN\n  Machine:                           ARM\n"
        info = AUDIT.parse_readelf_header(text, "a.o")
        self.assertEqual(info["class"], "ELF32")
        self.assertEqual(info["machine"], "ARM")
        with self.assertRaises(AUDIT.ToolOutputError):
            AUDIT.parse_readelf_header("not readelf", "a.o")

    def test_machine_matches_arch(self) -> None:
        policy = json.loads(POLICY_PATH.read_text(encoding="utf-8"))["artifact_audit"]
        self.assertTrue(AUDIT.machine_matches_arch("Advanced Micro Devices X86-64", "ELF64", "x86_64", policy))
        self.assertFalse(AUDIT.machine_matches_arch("AArch64", "ELF64", "arm", policy))
        self.assertTrue(AUDIT.machine_matches_arch("AArch64", "ELF64", "aarch64", policy))
        self.assertTrue(AUDIT.machine_matches_arch("Intel 80386", "ELF32", "i386", policy))
        self.assertFalse(AUDIT.machine_matches_arch("Intel 80386", "ELF32", "x86_64", policy))

    def test_parse_linker_map(self) -> None:
        text = (
            "LOAD build/libc.a\n"
            "Archive member included to satisfy reference: core/kernel/src/lib/base/string.c.o\n"
            "0x0000000000001000        memcpy          0x0000000000000020 core/kernel/src/lib/base/string.c.o\n"
            "0x0000000000001040        memset          0x0000000000000010 core/lib/string/string.o\n"
        )
        parsed = AUDIT.parse_linker_map(text)
        self.assertIn("build/libc.a", parsed["loaded_members"])
        self.assertIn("core/kernel/src/lib/base/string.c.o", parsed["loaded_members"])
        self.assertEqual(parsed["hosted_members"], ["build/libc.a"])
        self.assertEqual(parsed["symbol_definition_sources"]["memcpy"], ["core/kernel/src/lib/base/string.c.o"])


class MissingInputTests(unittest.TestCase):
    def test_missing_artifact_is_blocked_not_pass(self) -> None:
        report, code = AUDIT.run_audit(["does-not-exist.o"], policy_path=POLICY_PATH)
        self.assertEqual(code, 2)
        self.assertEqual(report["status"], "BLOCKED")
        self.assertTrue(report["blocked_reasons"])

    def test_no_inputs_is_blocked_or_not_run(self) -> None:
        report, code = AUDIT.run_audit([], policy_path=POLICY_PATH)
        self.assertEqual(code, 2)
        self.assertIn(report["status"], {"BLOCKED", "NOT_RUN"})

    def test_missing_nm_tool_is_blocked(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dummy = Path(tmp) / "dummy.o"
            dummy.write_bytes(b"")
            with mock.patch.object(AUDIT, "find_tool", side_effect=lambda *names: None):
                report, code = AUDIT.run_audit([str(dummy)], policy_path=POLICY_PATH)
        self.assertEqual(code, 2)
        self.assertEqual(report["status"], "BLOCKED")
        self.assertTrue(any("nm" in reason for reason in report["blocked_reasons"]))

    def test_missing_readelf_tool_is_blocked(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dummy = Path(tmp) / "dummy.o"
            dummy.write_bytes(b"")
            real_find = AUDIT.find_tool

            def fake_find(*names: str):
                if names[0] == "nm":
                    return real_find(*names)
                return None

            with mock.patch.object(AUDIT, "find_tool", side_effect=fake_find):
                report, code = AUDIT.run_audit([str(dummy)], policy_path=POLICY_PATH)
        self.assertEqual(code, 2)
        self.assertEqual(report["status"], "BLOCKED")

    def test_missing_manifest_artifact_is_blocked(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            manifest = Path(tmp) / "manifest.json"
            manifest.write_text(json.dumps({
                "targets": [{"name": "kernel.elf", "kind": "executable", "layer": "kernel",
                             "artifacts": ["missing-kernel.o"]}]
            }), encoding="utf-8")
            report, code = AUDIT.run_audit([], policy_path=POLICY_PATH, manifest_paths=[manifest])
        self.assertEqual(code, 2)
        self.assertEqual(report["status"], "BLOCKED")

    def test_missing_linker_map_is_blocked(self) -> None:
        report, code = AUDIT.run_audit(
            [], policy_path=POLICY_PATH, map_paths=[Path("missing.map")]
        )
        self.assertEqual(code, 2)
        self.assertEqual(report["status"], "BLOCKED")

    def test_malformed_manifest_is_blocked(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            manifest = Path(tmp) / "manifest.json"
            manifest.write_text("{broken", encoding="utf-8")
            report, code = AUDIT.run_audit([], policy_path=POLICY_PATH, manifest_paths=[manifest])
        self.assertEqual(code, 2)
        self.assertEqual(report["status"], "BLOCKED")


@unittest.skipUnless(GCC, "GCC/Clang is required for compile-link artifact tests")
class CompilerArtifactTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def compile(self, source: str, name: str, extra: list[str] | None = None) -> Path:
        src = self.root / f"{name}.c"
        obj = self.root / f"{name}.o"
        src.write_text(source, encoding="utf-8")
        proc = subprocess.run(
            [GCC, "-ffreestanding", "-fno-builtin", "-Wall", "-Wextra", *(extra or []), "-c", str(src), "-o", str(obj)],
            capture_output=True, text=True, check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        return obj

    def link(self, objects: list[Path], name: str, extra: list[str] | None = None) -> Path:
        output = self.root / name
        proc = subprocess.run(
            [GCC, "-nostdlib", "-nodefaultlibs", "-no-pie", "-Wl,-e,_start", "-Wl,--build-id=none",
             *(extra or []), *[str(obj) for obj in objects], "-o", str(output)],
            capture_output=True, text=True, check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        return output

    def test_missing_runtime_symbol_only_fails_at_link_boundary(self) -> None:
        obj = self.compile(
            "typedef __SIZE_TYPE__ size_t;\n"
            "void *memcpy(void *, const void *, size_t);\n"
            "void _start(void) { char b[4]; memcpy(b, \"x\", 4); for (;;) {} }\n",
            "caller",
        )
        loose_report, loose_code = AUDIT.run_audit([str(obj)], policy_path=POLICY_PATH)
        self.assertEqual(loose_code, 0, loose_report)
        self.assertFalse(loose_report["boundaries"][0]["evaluated"])
        self.assertIn("memcpy", loose_report["boundaries"][0]["unresolved_inventory"])

        group = AUDIT.Boundary("services_link", "link", [obj], layer="services", evaluated=True)
        link_report, link_code = AUDIT.run_audit([], policy_path=POLICY_PATH, link_groups=[group])
        self.assertEqual(link_code, 1)
        self.assertEqual(link_report["violations"][0]["rule"], "missing-runtime-symbol")

        impl = self.compile(
            "typedef __SIZE_TYPE__ size_t;\n"
            "void *memcpy(void *d, const void *s, size_t n) { (void)s; (void)n; return d; }\n",
            "impl",
        )
        good_group = AUDIT.Boundary("services_link_ok", "link", [obj, impl], layer="services", evaluated=True)
        good_report, good_code = AUDIT.run_audit([], policy_path=POLICY_PATH, link_groups=[good_group])
        self.assertEqual(good_code, 0, good_report)

    def test_mutation_disabling_link_boundary_misses_missing_runtime(self) -> None:
        obj = self.compile(
            "typedef __SIZE_TYPE__ size_t;\n"
            "void *memcpy(void *, const void *, size_t);\n"
            "void use(void) { char b[4]; memcpy(b, \"x\", 4); }\n",
            "caller_mutation",
        )
        mutated = AUDIT.Boundary("services_link", "link", [obj], layer="services", evaluated=False)
        report, code = AUDIT.run_audit([], policy_path=POLICY_PATH, link_groups=[mutated])
        self.assertEqual(code, 0, report)

    def test_duplicate_strong_definitions_detected_in_one_boundary(self) -> None:
        source = (
            "typedef __SIZE_TYPE__ size_t;\n"
            "void *memset(void *s, int c, size_t n) { (void)c; (void)n; return s; }\n"
        )
        a = self.compile(source + "void _start(void) { for (;;) {} }\n", "dup_a")
        b = self.compile(source, "dup_b")
        group = AUDIT.Boundary("dup_link", "link", [a, b], layer="services", evaluated=True)
        report, code = AUDIT.run_audit([], policy_path=POLICY_PATH, link_groups=[group])
        self.assertEqual(code, 1)
        self.assertTrue(any(v["rule"] == "duplicate-strong-symbol" and v["symbol"] == "memset"
                            for v in report["violations"]))

    def test_independent_executables_are_not_duplicates(self) -> None:
        source = (
            "typedef __SIZE_TYPE__ size_t;\n"
            "void *memset(void *s, int c, size_t n) { (void)c; (void)n; return s; }\n"
            "void _start(void) { char b[4]; memset(b, 0, 4); for (;;) {} }\n"
        )
        obj_a = self.compile(source, "exec_a")
        obj_b = self.compile(source, "exec_b")
        exe_a = self.link([obj_a], "exec_a.elf")
        exe_b = self.link([obj_b], "exec_b.elf")
        report, code = AUDIT.run_audit(
            [str(exe_a), str(exe_b)], policy_path=POLICY_PATH, independent_boundaries=True
        )
        self.assertEqual(code, 0, report)
        self.assertEqual(len(report["boundaries"]), 2)
        self.assertFalse(any(v["rule"] == "duplicate-strong-symbol" for v in report["violations"]))

    def test_unexpected_weak_fallback_detected_and_adapter_allowed(self) -> None:
        source = (
            "typedef __SIZE_TYPE__ size_t;\n"
            "__attribute__((weak)) void *memset(void *s, int c, size_t n) { (void)c; (void)n; return s; }\n"
        )
        bad_dir = self.root / "bad"
        bad_dir.mkdir()
        bad_src = bad_dir / "weak.c"
        bad_src.write_text(source, encoding="utf-8")
        bad_obj = bad_dir / "bad_weak.o"
        subprocess.run([GCC, "-ffreestanding", "-fno-builtin", "-c", str(bad_src), "-o", str(bad_obj)], check=True)
        report, code = AUDIT.run_audit([str(bad_obj)], policy_path=POLICY_PATH)
        self.assertEqual(code, 1)
        self.assertTrue(any(v["rule"] == "unexpected-weak-fallback" for v in report["violations"]))

        good_dir = self.root / "core/lib/runtime/src"
        good_dir.mkdir(parents=True)
        good_src = good_dir / "freestanding_string.c"
        good_src.write_text(source, encoding="utf-8")
        good_obj = good_dir / "freestanding_string.o"
        subprocess.run([GCC, "-ffreestanding", "-fno-builtin", "-c", str(good_src), "-o", str(good_obj)], check=True)
        good_report, good_code = AUDIT.run_audit([str(good_obj)], policy_path=POLICY_PATH)
        self.assertEqual(good_code, 0, good_report)

    def test_illegal_hosted_dependency_and_hosted_boundary(self) -> None:
        obj = self.compile(
            "int printf(const char *, ...);\n"
            "void use(void) { printf(\"hello\"); }\n",
            "hosted_call",
        )
        group = AUDIT.Boundary("native_link", "link", [obj], layer="services", evaluated=True)
        report, code = AUDIT.run_audit([], policy_path=POLICY_PATH, link_groups=[group])
        self.assertEqual(code, 1)
        self.assertTrue(any(v["rule"] == "illegal-hosted-libc-dependency" and v["symbol"] == "printf"
                            for v in report["violations"]))
        hosted_group = AUDIT.Boundary("hosted_link", "link", [obj], layer="hosted_tests", hosted=True, evaluated=True)
        hosted_report, hosted_code = AUDIT.run_audit([], policy_path=POLICY_PATH, link_groups=[hosted_group])
        self.assertEqual(hosted_code, 0, hosted_report)

    def test_kernel_private_runtime_object_rejected_for_service_link(self) -> None:
        private_dir = self.root / "core/kernel/src/lib/base"
        private_dir.mkdir(parents=True)
        src = private_dir / "string.c"
        src.write_text("int kernel_private_symbol;\n", encoding="utf-8")
        obj = private_dir / "string.c.o"
        subprocess.run([GCC, "-ffreestanding", "-fno-builtin", "-c", str(src), "-o", str(obj)], check=True)
        group = AUDIT.Boundary("services_link", "link", [obj], layer="services", evaluated=True)
        report, code = AUDIT.run_audit([], policy_path=POLICY_PATH, link_groups=[group])
        self.assertEqual(code, 1)
        self.assertTrue(any(v["rule"] == "kernel-private-runtime-linked" for v in report["violations"]))

    def test_architecture_mismatch_detected(self) -> None:
        source = "void _start(void) { for (;;) {} }\n"
        obj = self.compile(source, "arch_obj")
        exe = self.link([obj], "arch.elf")
        report, code = AUDIT.run_audit(
            [str(exe)], policy_path=POLICY_PATH, target_arch="aarch64", target_layer="services"
        )
        self.assertEqual(code, 1)
        self.assertTrue(any(v["rule"] == "architecture-mismatch" for v in report["violations"]))

    def test_32bit_missing_compiler_helper_when_supported(self) -> None:
        probe_src = self.root / "probe32.c"
        probe_src.write_text("int probe;\n", encoding="utf-8")
        probe = subprocess.run(
            [GCC, "-m32", "-c", str(probe_src), "-o", str(self.root / "probe32.o")],
            capture_output=True, text=True, check=False,
        )
        if probe.returncode != 0:
            self.skipTest("32-bit multilib is unavailable")
        helper = self.compile(
            "typedef unsigned long long u64;\n"
            "u64 div64(u64 a, u64 b) { return a / b; }\n",
            "helper32", extra=["-m32", "-O2"],
        )
        group = AUDIT.Boundary("helper_link", "link", [helper], layer="services", arch="i386", evaluated=True)
        report, code = AUDIT.run_audit([], policy_path=POLICY_PATH, link_groups=[group])
        self.assertEqual(code, 1)
        self.assertTrue(any(v["rule"] == "missing-compiler-helper" for v in report["violations"]))

    def test_weak_undefined_optional_hook_is_not_a_link_failure(self) -> None:
        obj = self.compile(
            "extern void optional_hook(void) __attribute__((weak));\n"
            "void _start(void) { if (optional_hook) optional_hook(); for (;;) {} }\n",
            "weak_undef",
            extra=["-fno-pic", "-fno-pie"],
        )
        group = AUDIT.Boundary("kernel", "link", [obj], layer="kernel", evaluated=True)
        report, code = AUDIT.run_audit([], policy_path=POLICY_PATH, link_groups=[group])
        self.assertEqual(code, 0, report)
        self.assertIn("optional_hook", report["boundaries"][0]["weak_undefined_symbols"])

    def test_arch_compiler_rt_weak_helper_is_allowed(self) -> None:
        arch_dir = self.root / "core/arch/riscv/riscv32"
        arch_dir.mkdir(parents=True)
        src = arch_dir / "compiler_rt.c"
        obj = arch_dir / "compiler_rt.c.o"
        src.write_text(
            "typedef unsigned long long u64;\n"
            "__attribute__((weak)) u64 __umoddi3(u64 n, u64 d) { (void)d; return n; }\n"
            "void _start(void) { if (__umoddi3(7ULL, 3ULL) == 99ULL) for (;;) {} for (;;) {} }\n",
            encoding="utf-8",
        )
        subprocess.run([GCC, "-ffreestanding", "-fno-builtin", "-c", str(src), "-o", str(obj)], check=True)
        exe = self.link([obj], "compiler_rt.elf")
        report, code = AUDIT.run_audit([str(exe)], policy_path=POLICY_PATH, target_layer="kernel")
        self.assertEqual(code, 0, report)
        self.assertIn("__umoddi3", report["boundaries"][0]["weak_defined"])

    def test_linker_script_probe_symbol_is_not_a_link_failure(self) -> None:
        obj = self.compile(
            "extern char BH_KERNEL_LOAD_BASE[];\n"
            "void *_start(void) { return BH_KERNEL_LOAD_BASE; }\n",
            "linker_probe",
            extra=["-fno-pic", "-fno-pie"],
        )
        group = AUDIT.Boundary("kernel", "link", [obj], layer="kernel", evaluated=True)
        report, code = AUDIT.run_audit([], policy_path=POLICY_PATH, link_groups=[group])
        self.assertEqual(code, 0, report)
        self.assertIn("BH_KERNEL_LOAD_BASE", report["boundaries"][0]["undefined_symbols"])

    def test_malformed_tool_output_is_failure_not_pass(self) -> None:
        obj = self.compile("void _start(void) { for (;;) {} }\n", "dummy")
        with mock.patch.object(AUDIT, "audit_nm", side_effect=AUDIT.ToolOutputError("garbage output")):
            report, code = AUDIT.run_audit([str(obj)], policy_path=POLICY_PATH)
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "FAIL")
        self.assertTrue(any(v["rule"] == "malformed-tool-output" for v in report["violations"]))

    def test_paths_with_spaces_are_handled(self) -> None:
        spaced = self.root / "build with space"
        spaced.mkdir()
        src = spaced / "file with space.c"
        obj = spaced / "file with space.o"
        src.write_text("void _start(void) { for (;;) {} }\n", encoding="utf-8")
        subprocess.run([GCC, "-ffreestanding", "-fno-builtin", "-c", str(src), "-o", str(obj)], check=True)
        report, code = AUDIT.run_audit([str(obj)], policy_path=POLICY_PATH)
        self.assertEqual(code, 0, report)
        self.assertIn("file with space.o", report["artifacts_checked"][0])

    def test_linker_map_audit_detects_hosted_and_kernel_private_members(self) -> None:
        map_file = self.root / "kernel.map"
        map_file.write_text(
            "LOAD /usr/lib/libc.a\n"
            "core/kernel/src/lib/base/string.c.o\n",
            encoding="utf-8",
        )
        report, code = AUDIT.run_audit(
            [], policy_path=POLICY_PATH, map_paths=[map_file], map_target_layer="services"
        )
        self.assertEqual(code, 1)
        rules = {v["rule"] for v in report["violations"]}
        self.assertIn("kernel-private-runtime-linked", rules)
        self.assertIn("illegal-hosted-libc-dependency", rules)

    def test_report_is_deterministic(self) -> None:
        obj = self.compile(
            "typedef __SIZE_TYPE__ size_t;\n"
            "void *memcpy(void *, const void *, size_t);\n"
            "void use(void) { char b[4]; memcpy(b, \"x\", 4); }\n",
            "deterministic",
        )
        group = AUDIT.Boundary("link", "link", [obj], layer="services", evaluated=True)
        first, code1 = AUDIT.run_audit([], policy_path=POLICY_PATH, link_groups=[group])
        second, code2 = AUDIT.run_audit([], policy_path=POLICY_PATH, link_groups=[group])
        self.assertEqual(code1, code2)
        self.assertEqual(json.dumps(first, sort_keys=True), json.dumps(second, sort_keys=True))
        self.assertEqual(AUDIT.format_text(first), AUDIT.format_text(second))

    def test_cli_json_entry_point(self) -> None:
        obj = self.compile("void _start(void) { for (;;) {} }\n", "cli_obj")
        result = subprocess.run(
            [sys.executable, str(AUDIT_PATH), str(obj), "--json"],
            capture_output=True, text=True, check=False,
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        payload = json.loads(result.stdout)
        self.assertEqual(payload["status"], "PASS")


if __name__ == "__main__":
    unittest.main()
