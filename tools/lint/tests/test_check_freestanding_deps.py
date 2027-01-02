#!/usr/bin/env python3
"""Unit and regression tests for the freestanding dependency checker."""

from __future__ import annotations

import importlib.util
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
CHECKER_PATH = Path(__file__).resolve().parents[1] / "check_freestanding_deps.py"
POLICY_PATH = REPO_ROOT / "tools/lint/policies/freestanding_runtime_ownership.json"

SPEC = importlib.util.spec_from_file_location("check_freestanding_deps", CHECKER_PATH)
assert SPEC is not None and SPEC.loader is not None
CHECKER = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = CHECKER
SPEC.loader.exec_module(CHECKER)


def make_repo(root: Path, files: dict[str, str], with_standard_headers: bool = True) -> Path:
    for relative, content in files.items():
        path = root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8")
    if with_standard_headers:
        standard = root / "core/lib/bharatlibc/include/standard"
        standard.mkdir(parents=True, exist_ok=True)
        for header in ("string.h", "stdlib.h", "stdio.h", "unistd.h", "time.h", "errno.h", "assert.h", "ctype.h", "inttypes.h"):
            if not (standard / header).exists():
                (standard / header).write_text("/* synthetic approved header */\n", encoding="utf-8")
        (standard / "sys").mkdir(exist_ok=True)
        (standard / "sys/types.h").write_text("/* synthetic */\n", encoding="utf-8")
    return root


class DependencyCheckerTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def scan(self, files: dict[str, str], **kwargs):
        make_repo(self.root, files)
        report, code, _ = CHECKER.run_check(
            self.root,
            POLICY_PATH,
            no_baseline=True,
            **kwargs,
        )
        return report, code

    def rules(self, report: dict) -> set[str]:
        return {item["rule"] for item in report["findings"]}

    def test_kernel_rejects_hosted_string_header(self) -> None:
        report, code = self.scan({"core/kernel/src/main.c": "#include <string.h>\n"})
        self.assertEqual(code, 1)
        self.assertIn("hosted-header", self.rules(report))

    def test_valid_freestanding_compilation_uses_compiler_headers(self) -> None:
        report, code = self.scan({
            "core/kernel/src/main.c": "#include <stddef.h>\n#include <stdint.h>\nint x;\n"
        })
        self.assertEqual(code, 0, report)
        self.assertEqual(report["findings"], [])

    def test_services_accept_bharatlibc_standard_header(self) -> None:
        report, code = self.scan({"core/services/demo/main.c": "#include <string.h>\n#include <stdio.h>\n"})
        self.assertEqual(code, 0, report)

    def test_legitimate_bharat_native_header_passes(self) -> None:
        report, code = self.scan({
            "core/services/demo/main.c": "#include <bharat/runtime/freestanding_string.h>\n"
        })
        self.assertEqual(code, 0, report)

    def test_services_reject_hosted_only_header(self) -> None:
        report, code = self.scan({"core/services/demo/main.c": "#include <pthread.h>\n"})
        self.assertEqual(code, 1)
        self.assertIn("hosted-header", self.rules(report))

    def test_drivers_reject_standard_header(self) -> None:
        report, code = self.scan({"core/drivers/net/demo.c": "#include <string.h>\n"})
        self.assertEqual(code, 1)
        self.assertIn("hosted-header", self.rules(report))

    def test_compatibility_context_allows_posix_headers(self) -> None:
        report, code = self.scan({
            "core/personalities/compat/linux/demo.c": "#include <pthread.h>\n#include <sys/mman.h>\n"
        })
        self.assertEqual(code, 0, report)

    def test_hosted_tests_allow_libc_dependencies(self) -> None:
        report, code = self.scan({
            "quality/tests/test_demo.c": "#include <stdio.h>\n#include <pthread.h>\n#include <sys/mman.h>\n"
        })
        self.assertEqual(code, 0, report)

    def test_authorized_third_party_context_is_distinguished(self) -> None:
        policy = CHECKER.PolicyView(CHECKER.load_policy(POLICY_PATH))
        name, ctx = policy.context_for("third_party/vendor/demo/string.h")
        self.assertEqual(name, "authorized_third_party")
        self.assertTrue(ctx["allow_hosted_only_headers"])

    def test_comments_and_strings_with_fake_includes_are_ignored(self) -> None:
        report, code = self.scan({
            "core/kernel/src/main.c": (
                "// #include <string.h>\n"
                "/*\n#include <stdlib.h>\n*/\n"
                "const char *text = \"#include <stdio.h>\";\n"
            )
        })
        self.assertEqual(code, 0, report)

    def test_include_syntax_variants_and_relative_paths(self) -> None:
        files = {
            "core/services/demo/main.c": (
                "#  include <pthread.h>\n"
                "#include \"../../kernel/include/lib/base/string.h\"\n"
            ),
            "core/kernel/include/lib/base/string.h": "#pragma once\n",
        }
        report, code = self.scan(files)
        self.assertEqual(code, 1)
        self.assertIn("hosted-header", self.rules(report))
        self.assertIn("kernel-private-include", self.rules(report))

    def test_kernel_private_include_from_services_rejected(self) -> None:
        report, code = self.scan({
            "core/services/demo/main.c": "#include <lib/base/string.h>\n"
        })
        self.assertEqual(code, 1)
        self.assertIn("kernel-private-include", self.rules(report))

    def test_local_quoted_string_header_shadowing(self) -> None:
        report, code = self.scan({
            "core/services/demo/string.h": "int marker;\n",
            "core/services/demo/main.c": "#include \"string.h\"\n",
        })
        self.assertEqual(code, 1)
        self.assertIn("header-shadowing", self.rules(report))

    def test_duplicate_generic_string_implementation_file(self) -> None:
        report, code = self.scan({
            "core/services/demo/string.c": "void *memset(void *p, int c, unsigned long n) { (void)c; (void)n; return p; }\n"
        })
        self.assertEqual(code, 1)
        self.assertIn("duplicate-string-implementation-file", self.rules(report))

    def test_new_conflicting_runtime_definition_detected(self) -> None:
        report, code = self.scan({
            "core/services/demo/memory.c": (
                "typedef __SIZE_TYPE__ size_t;\n"
                "void *memset(void *s, int c, size_t n) { (void)c; (void)n; return s; }\n"
            )
        })
        self.assertEqual(code, 1)
        self.assertIn("duplicate-runtime-definition", self.rules(report))

    def test_approved_runtime_definitions_are_accepted(self) -> None:
        definition = (
            "typedef __SIZE_TYPE__ size_t;\n"
            "void *memset(void *s, int c, size_t n) { (void)c; (void)n; return s; }\n"
        )
        report, code = self.scan({
            "core/kernel/src/lib/base/string.c": definition,
            "core/lib/string/string.c": definition,
            "core/lib/bharatlibc/src/core/memory.c": definition,
            "core/arch/arm/arm32/memops_fixture.c": definition,
        })
        self.assertEqual(code, 0, report)

    def test_approved_weak_runtime_adapter_is_accepted(self) -> None:
        report, code = self.scan({
            "core/lib/runtime/src/freestanding_string.c": (
                "typedef __SIZE_TYPE__ size_t;\n"
                "#pragma weak memset\n"
                "void *memset(void *s, int c, size_t n) { (void)c; (void)n; return s; }\n"
            )
        })
        self.assertEqual(code, 0, report)

    def test_unapproved_weak_fallback_detected(self) -> None:
        report, code = self.scan({
            "core/services/demo/weak.c": (
                "typedef __SIZE_TYPE__ size_t;\n"
                "__attribute__((weak)) void *memset(void *s, int c, size_t n) { (void)c; (void)n; return s; }\n"
            )
        })
        self.assertEqual(code, 1)
        self.assertIn("unauthorized-weak-fallback", self.rules(report))

    def test_manual_extern_declaration_detected(self) -> None:
        report, code = self.scan({
            "core/services/demo/use.c": (
                "typedef __SIZE_TYPE__ size_t;\n"
                "void *memcpy(void *dest, const void *src, size_t n);\n"
            )
        })
        self.assertEqual(code, 1)
        self.assertIn("manual-extern-declaration", self.rules(report))

    def test_direct_kernel_string_source_compile_detected(self) -> None:
        report, code = self.scan({
            "core/services/demo/CMakeLists.txt": "add_executable(demo main.c ../../kernel/src/lib/base/string.c)\n",
            "core/services/demo/main.c": "int main(void) { return 0; }\n",
        })
        self.assertEqual(code, 1)
        self.assertIn("kernel-private-string-source-compiled", self.rules(report))

    def test_approved_runtime_adapter_source_compile_allowed(self) -> None:
        report, code = self.scan({
            "core/services/demo/CMakeLists.txt": "add_executable(demo main.c ../../lib/runtime/src/freestanding_string.c)\n",
            "core/services/demo/main.c": "int main(void) { return 0; }\n",
        })
        self.assertEqual(code, 0, report)

    def test_compile_commands_host_resolution_detected(self) -> None:
        make_repo(self.root, {"core/services/demo/main.c": "#include <stdio.h>\n"})
        commands = self.root / "compile_commands.json"
        commands.write_text(json.dumps([{
            "directory": str(self.root),
            "file": str(self.root / "core/services/demo/main.c"),
            "command": "cc -c core/services/demo/main.c -o main.o",
            "output": "main.o",
        }]), encoding="utf-8")
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, no_baseline=True, compile_commands=[commands]
        )
        self.assertEqual(code, 1)
        self.assertIn("header-shadowing", self.rules(report))

    def test_compile_commands_approved_standard_header_resolution_passes(self) -> None:
        standard = self.root / "core/lib/bharatlibc/include/standard"
        make_repo(self.root, {
            "core/services/demo/main.c": "#include <string.h>\n",
            "core/lib/bharatlibc/include/standard/string.h": "/* approved */\n",
        })
        commands = self.root / "compile_commands.json"
        commands.write_text(json.dumps([{
            "directory": str(self.root),
            "file": str(self.root / "core/services/demo/main.c"),
            "arguments": ["cc", "-I", str(standard), "-c", str(self.root / "core/services/demo/main.c")],
            "output": "main.o",
        }]), encoding="utf-8")
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, no_baseline=True, compile_commands=[commands]
        )
        self.assertEqual(code, 0, report)

    def test_compile_commands_test_only_include_dir_detected(self) -> None:
        make_repo(self.root, {
            "core/services/demo/main.c": "#include \"test_only.h\"\n",
            "quality/tests/include/test_only.h": "int test_only;\n",
        })
        commands = self.root / "compile_commands.json"
        commands.write_text(json.dumps([{
            "directory": str(self.root),
            "file": str(self.root / "core/services/demo/main.c"),
            "arguments": ["cc", "-I", str(self.root / "quality/tests/include"), "-c", "main.c"],
        }]), encoding="utf-8")
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, no_baseline=True, compile_commands=[commands]
        )
        self.assertEqual(code, 1)
        self.assertIn("test-header-include", self.rules(report))

    def test_depfile_host_header_detected(self) -> None:
        make_repo(self.root, {"core/services/demo/main.c": "int x;\n"})
        depfile = self.root / "main.d"
        depfile.write_text(
            "core/services/demo/main.o: core/services/demo/main.c /usr/include/pthread.h core/kernel/include/lib/base/string.h\n",
            encoding="utf-8",
        )
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, no_baseline=True, depfiles=[depfile]
        )
        self.assertEqual(code, 1)
        finding_rules = {item["rule"] for item in report["findings"]}
        self.assertIn("hosted-header-resolution", finding_rules)
        self.assertIn("kernel-private-include", finding_rules)

    def test_preprocessor_trace_shadowing_detected(self) -> None:
        make_repo(self.root, {
            "core/services/demo/main.c": "#include <string.h>\n",
            "core/services/demo/shadow/string.h": "/* shadow */\n",
        })
        trace = self.root / "trace.txt"
        trace.write_text(". core/services/demo/shadow/string.h\n.. core/lib/bharatlibc/include/stddef.h\n", encoding="utf-8")
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, no_baseline=True,
            include_traces=[trace], trace_source="core/services/demo/main.c",
            trace_base_dir=self.root,
        )
        self.assertEqual(code, 1)
        self.assertIn("header-shadowing", self.rules(report))

    def test_cmake_file_api_shadowing_detected(self) -> None:
        make_repo(self.root, {
            "core/services/demo/main.c": "#include <string.h>\n",
            "core/services/demo/shadow/string.h": "/* shadow */\n",
        })
        reply = self.root / "build/.cmake/api/v1/reply"
        reply.mkdir(parents=True)
        (reply / "index-current.json").write_text(json.dumps({
            "reply": {"client-linter": {"query.json": {"responses": [
                {"kind": "codemodel", "version": {"major": 2, "minor": 6}, "jsonFile": "codemodel-v2.json"}
            ]}}}
        }), encoding="utf-8")
        (reply / "codemodel-v2.json").write_text(json.dumps({
            "configurations": [{"name": "Debug", "targets": [
                {"id": "demo::@1", "name": "demo", "jsonFile": "target-demo.json"}
            ]}]
        }), encoding="utf-8")
        (reply / "target-demo.json").write_text(json.dumps({
            "name": "demo",
            "sources": [{"path": str(self.root / "core/services/demo/main.c")}],
            "compileGroups": [{
                "includes": [{"path": str(self.root / "core/services/demo/shadow")}],
                "sourceIndexes": [0],
            }],
        }), encoding="utf-8")
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, no_baseline=True, cmake_file_api=[reply]
        )
        self.assertEqual(code, 1)
        self.assertIn("header-shadowing", self.rules(report))

    def test_malformed_metadata_reports_blocked_when_required(self) -> None:
        make_repo(self.root, {"core/services/demo/main.c": "int x;\n"})
        bad = self.root / "compile_commands.json"
        bad.write_text("{not json", encoding="utf-8")
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, no_baseline=True,
            compile_commands=[bad], require_metadata=True,
        )
        self.assertEqual(code, 2)
        self.assertEqual(report["status"], "BLOCKED")
        self.assertEqual(report["metadata"]["status"], "BLOCKED")

    def test_baseline_hides_known_finding_and_stale_entry_fails_strict(self) -> None:
        make_repo(self.root, {"core/services/demo/main.c": "#include <pthread.h>\n"})
        baseline = self.root / "baseline.txt"
        baseline.write_text(
            "hosted-header|core/services/demo/main.c|1|services|pthread.h\n",
            encoding="utf-8",
        )
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, baseline_path=baseline, strict=True
        )
        self.assertEqual(code, 0, report)
        self.assertEqual(report["new_findings"], 0)

        # Fix the finding; the baseline entry is now stale and is reported.
        (self.root / "core/services/demo/main.c").write_text("#include <stdlib.h>\n", encoding="utf-8")
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, baseline_path=baseline, strict=True
        )
        self.assertEqual(code, 0, report)
        self.assertTrue(report["stale_baseline_entries"])
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, baseline_path=baseline, strict=True,
            fail_on_stale_baseline=True,
        )
        self.assertEqual(code, 1)
        self.assertTrue(report["stale_baseline_entries"])

    def test_incorrect_baseline_entries_are_rejected(self) -> None:
        baseline = self.root / "bad-baseline.txt"
        baseline.write_text(
            "# comment\n"
            "hosted-header|core/services/a.c|1|services|pthread.h\n"
            "bad-field-count|only-two\n"
            "unknown-rule|core/services/a.c|1|services|pthread.h\n"
            "hosted-header|/absolute/path.c|1|services|pthread.h\n"
            "hosted-header|core/services/a.c|not-a-line|services|pthread.h\n"
            "hosted-header|core/services/a.c|1|services|pthread.h\n"
            "hosted-header|core/services/a.c|1|services|pthread.h\n",
            encoding="utf-8",
        )
        entries, errors = CHECKER.parse_baseline(baseline)
        self.assertEqual(len(entries), 1)
        self.assertGreaterEqual(len(errors), 5)
        self.assertTrue(any("unknown baseline rule" in error for error in errors))
        self.assertTrue(any("duplicate baseline entry" in error for error in errors))

    def test_malformed_baseline_fails_even_without_strict(self) -> None:
        make_repo(self.root, {"core/services/demo/main.c": "int x;\n"})
        baseline = self.root / "bad.txt"
        baseline.write_text("broken|entry\n", encoding="utf-8")
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, baseline_path=baseline, strict=False
        )
        self.assertEqual(code, 1)
        self.assertTrue(report["malformed_baseline_entries"])

    def test_changed_file_scanning_filters_findings(self) -> None:
        make_repo(self.root, {
            "core/services/a/main.c": "#include <pthread.h>\n",
            "core/services/b/main.c": "#include <signal.h>\n",
        })
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, no_baseline=True,
            changed_files=["core/services/b/main.c"],
        )
        self.assertEqual(code, 1)
        self.assertEqual({item["file"] for item in report["findings"]}, {"core/services/b/main.c"})
        report_clean, code_clean, _ = CHECKER.run_check(
            self.root, POLICY_PATH, no_baseline=True,
            changed_files=["core/services/c/clean.c"],
        )
        self.assertEqual(code_clean, 0)
        self.assertEqual(report_clean["findings"], [])

    def test_paths_with_spaces_and_windows_backslashes(self) -> None:
        self.assertEqual(CHECKER.normalize_path("core\\services\\demo\\main.c"), "core/services/demo/main.c")
        self.assertEqual(CHECKER.normalize_path("./core//services/./main.c"), "core/services/main.c")
        spaced_root = self.root / "repo with space"
        make_repo(spaced_root, {"core/services/demo folder/main.c": "#include <pthread.h>\n"})
        report, code, _ = CHECKER.run_check(spaced_root, POLICY_PATH, no_baseline=True)
        self.assertEqual(code, 1)
        self.assertEqual(report["findings"][0]["file"], "core/services/demo folder/main.c")

    def test_diagnostic_output_is_deterministic(self) -> None:
        make_repo(self.root, {
            "core/services/demo/main.c": "#include <pthread.h>\n#include <signal.h>\n",
            "core/kernel/src/k.c": "#include <string.h>\n",
        })
        first, code1, _ = CHECKER.run_check(self.root, POLICY_PATH, no_baseline=True)
        second, code2, _ = CHECKER.run_check(self.root, POLICY_PATH, no_baseline=True)
        self.assertEqual(code1, code2)
        self.assertEqual(json.dumps(first, sort_keys=True), json.dumps(second, sort_keys=True))
        text1 = CHECKER._format_text(first)
        text2 = CHECKER._format_text(second)
        self.assertEqual(text1, text2)

    def test_mutation_disabling_header_check_misses_regression_fixture(self) -> None:
        make_repo(self.root, {"core/kernel/src/main.c": "#include <string.h>\n"})
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, no_baseline=True,
            enabled_checks={"ownership"},
        )
        self.assertEqual(code, 0)
        self.assertNotIn("hosted-header", self.rules(report))

    def test_mutation_disabling_ownership_check_misses_duplicate_definition(self) -> None:
        make_repo(self.root, {
            "core/services/demo/weak.c": (
                "typedef __SIZE_TYPE__ size_t;\n"
                "__attribute__((weak)) void *memset(void *s, int c, size_t n) { (void)c; (void)n; return s; }\n"
            )
        })
        report, code, _ = CHECKER.run_check(
            self.root, POLICY_PATH, no_baseline=True,
            enabled_checks={"headers"},
        )
        self.assertEqual(code, 0)
        self.assertNotIn("unauthorized-weak-fallback", self.rules(report))

    def test_cli_json_entry_point(self) -> None:
        make_repo(self.root, {"core/services/demo/main.c": "#include <pthread.h>\n"})
        baseline = self.root / "baseline.txt"
        baseline.write_text("", encoding="utf-8")
        result = subprocess.run(
            [
                sys.executable, str(CHECKER_PATH),
                "--root", str(self.root),
                "--policy", str(POLICY_PATH),
                "--baseline", str(baseline),
                "--strict", "--format", "json",
            ],
            capture_output=True, text=True, check=False,
        )
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        payload = json.loads(result.stdout)
        self.assertEqual(payload["status"], "FAIL")
        self.assertEqual(payload["findings"][0]["rule"], "hosted-header")


if __name__ == "__main__":
    unittest.main()
