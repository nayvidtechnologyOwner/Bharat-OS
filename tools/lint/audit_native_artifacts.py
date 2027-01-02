#!/usr/bin/env python3
"""Portable native artifact and symbol audit for BH-BUILD-P0-009.

Consumes object files, static libraries, ELF executables, linker maps and
JSON build manifests.  It uses ``nm``/``readelf`` or their LLVM equivalents.
Dependency closure is evaluated only at a real link boundary (an ELF
executable, a manifest target or an explicit link group).  An individual
object or archive reports an inventory and unresolved symbols as evidence,
not as an unconditional failure.

Status codes:
  0  PASS
  1  FAIL (violation or malformed tool output)
  2  BLOCKED (missing artifact, missing tool, or unreadable required input)
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_freestanding_deps import normalize_path  # noqa: E402

TOOL_NAME = "audit_native_artifacts"
SCHEMA_VERSION = 1
DEFAULT_POLICY = "tools/lint/policies/freestanding_runtime_ownership.json"

EXIT_PASS = 0
EXIT_FAIL = 1
EXIT_BLOCKED = 2

SYMBOL_NAME_RE = re.compile(r"^[A-Za-z_.$][A-Za-z0-9_.$@]*$")
KERNEL_PRIVATE_RE = re.compile(r"(core/)?kernel/src/lib/base/string\.c(\.o)?$|(^|/)lib/base/string\.c(\.o)?$")


class ToolUnavailable(Exception):
    pass


class ToolOutputError(Exception):
    pass


class ArtifactError(Exception):
    pass


@dataclass
class SymbolEntry:
    artifact: str
    member: str
    symbol: str
    kind: str  # strong | weak | undefined | weak-undefined

    @property
    def label(self) -> str:
        return f"{self.artifact}[{self.member}]" if self.member else self.artifact


@dataclass
class ArtifactInfo:
    path: Path
    label: str
    kind: str
    symbols: list[SymbolEntry] = field(default_factory=list)
    architecture: dict = field(default_factory=dict)
    errors: list[str] = field(default_factory=list)


@dataclass
class Boundary:
    name: str
    kind: str
    artifacts: list[Path]
    layer: str | None = None
    arch: str | None = None
    hosted: bool = False
    evaluated: bool = False
    map_files: list[Path] = field(default_factory=list)


@dataclass
class Violation:
    rule: str
    boundary: str
    artifact: str
    symbol: str
    message: str

    def as_dict(self) -> dict:
        return {
            "rule": self.rule,
            "boundary": self.boundary,
            "artifact": self.artifact,
            "symbol": self.symbol,
            "message": self.message,
        }


@dataclass
class Report:
    status: str = "PASS"
    artifacts_checked: list[str] = field(default_factory=list)
    boundaries: list[dict] = field(default_factory=list)
    violations: list[Violation] = field(default_factory=list)
    blocked_reasons: list[str] = field(default_factory=list)
    notes: list[str] = field(default_factory=list)
    map_reports: list[dict] = field(default_factory=list)


def find_tool(*names: str) -> str | None:
    for name in names:
        found = shutil.which(name)
        if found:
            return found
    return None


def _run(command: list[str]) -> subprocess.CompletedProcess[str]:
    try:
        return subprocess.run(command, capture_output=True, text=True, check=False)
    except FileNotFoundError as exc:
        raise ToolUnavailable(f"Tool not found: {command[0]}") from exc
    except OSError as exc:
        raise ToolUnavailable(f"Cannot execute {command[0]}: {exc}") from exc


def parse_nm_output(text: str, artifact_label: str) -> list[SymbolEntry]:
    entries: list[SymbolEntry] = []
    for line_no, raw in enumerate(text.splitlines(), start=1):
        line = raw.rstrip("\r").strip()
        if not line or line.rstrip(".").lower().endswith("no symbols"):
            continue
        if ": " not in line:
            raise ToolOutputError(
                f"{artifact_label}:{line_no}: malformed nm output line: {raw!r}"
            )
        file_part, rest = line.split(": ", 1)
        fields = rest.split()
        if len(fields) < 2:
            raise ToolOutputError(
                f"{artifact_label}:{line_no}: malformed nm record: {raw!r}"
            )
        symbol, type_token = fields[0], fields[1]
        if not SYMBOL_NAME_RE.match(symbol):
            raise ToolOutputError(
                f"{artifact_label}:{line_no}: invalid symbol name: {symbol!r}"
            )
        if len(type_token) != 1:
            raise ToolOutputError(
                f"{artifact_label}:{line_no}: invalid nm symbol type: {type_token!r}"
            )
        type_char = type_token
        if type_char not in "ABCDGINPRSTUVWabcdefginprsuvw?":
            raise ToolOutputError(
                f"{artifact_label}:{line_no}: unknown nm symbol type: {type_token!r}"
            )
        if type_char == "U":
            kind = "undefined"
        elif type_char in "WwVv":
            kind = "weak" if type_char in "WV" else "weak-undefined"
        elif type_char in "N?":
            continue
        else:
            kind = "strong"
        member = ""
        normalized_file = normalize_path(file_part)
        label = normalized_file
        if "[" in normalized_file and normalized_file.endswith("]"):
            base, _, member_part = normalized_file.rpartition("[")
            label = base
            member = member_part[:-1]
        entries.append(SymbolEntry(label, member, symbol, kind))
    return entries


def audit_nm(artifact: Path, nm_tool: str) -> list[SymbolEntry]:
    result = _run([nm_tool, "-P", "-g", "-A", str(artifact)])
    if result.returncode != 0:
        detail = (result.stderr or result.stdout).strip()
        raise ToolOutputError(f"nm failed for '{artifact}': {detail or 'exit ' + str(result.returncode)}")
    return parse_nm_output(result.stdout, normalize_path(artifact))


def parse_readelf_header(text: str, artifact_label: str) -> dict:
    info: dict[str, str] = {}
    for key in ("Class", "Type", "Machine"):
        match = re.search(rf"^\s*{key}:\s*(.+?)\s*$", text, re.MULTILINE)
        if match:
            info[key.lower()] = match.group(1).strip()
    if "machine" not in info:
        raise ToolOutputError(f"{artifact_label}: readelf header has no Machine field")
    return info


def audit_readelf_header(artifact: Path, readelf_tool: str) -> dict:
    result = _run([readelf_tool, "-h", str(artifact)])
    if result.returncode != 0:
        detail = (result.stderr or result.stdout).strip()
        raise ToolOutputError(f"readelf failed for '{artifact}': {detail or 'exit ' + str(result.returncode)}")
    return parse_readelf_header(result.stdout, normalize_path(artifact))


def artifact_kind(path: Path) -> str:
    suffix = path.suffix.lower()
    if suffix == ".a" or suffix == ".lib":
        return "archive"
    if suffix in {".o", ".obj"}:
        return "object"
    try:
        with path.open("rb") as handle:
            magic = handle.read(4)
    except OSError:
        return "unknown"
    if magic == b"\x7fELF":
        return "elf"
    return "unknown"


def machine_matches_arch(machine: str, elf_class: str, expected_arch: str, audit_policy: dict) -> bool:
    aliases = audit_policy["architectures"].get(expected_arch)
    if not aliases:
        return False
    machine_lower = machine.lower()
    if not any(alias.lower() in machine_lower or machine_lower in alias.lower() for alias in aliases):
        return False
    if expected_arch in audit_policy.get("thirty_two_bit", []):
        return elf_class.upper() == "ELF32"
    if expected_arch in {"x86_64", "aarch64", "riscv64"}:
        return elf_class.upper() == "ELF64"
    return True


def resolve_artifact(path_text: str, base: Path) -> Path:
    raw = path_text.replace("\\", os.sep) if os.name == "nt" else path_text
    candidate = Path(raw)
    if candidate.is_absolute():
        return candidate
    first = base / candidate
    if first.exists():
        return first
    return candidate


def load_manifest(path: Path) -> list[Boundary]:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, json.JSONDecodeError) as exc:
        raise ArtifactError(f"Cannot read manifest '{path}': {exc}") from exc
    if not isinstance(data, dict) or not isinstance(data.get("targets"), list):
        raise ArtifactError(f"Malformed manifest '{path}': expected an object with a targets array")
    boundaries: list[Boundary] = []
    for index, target in enumerate(data["targets"]):
        if not isinstance(target, dict):
            raise ArtifactError(f"Malformed manifest target {index}: expected object")
        name = target.get("name")
        artifacts = target.get("artifacts")
        if not isinstance(name, str) or not name or not isinstance(artifacts, list) or not artifacts:
            raise ArtifactError(f"Malformed manifest target {index}: name and non-empty artifacts are required")
        paths = []
        for item in artifacts:
            if not isinstance(item, str) or not item:
                raise ArtifactError(f"Malformed manifest target '{name}': invalid artifact entry")
            paths.append(resolve_artifact(item, path.parent))
        kind = target.get("kind", "link")
        if kind not in {"executable", "link", "object", "archive"}:
            raise ArtifactError(f"Malformed manifest target '{name}': invalid kind '{kind}'")
        boundaries.append(
            Boundary(
                name=name,
                kind=kind,
                artifacts=paths,
                layer=target.get("layer"),
                arch=target.get("arch"),
                hosted=bool(target.get("hosted", False)),
                evaluated=bool(target.get("evaluate", True)) and kind in {"executable", "link"},
                map_files=[resolve_artifact(m, path.parent) for m in target.get("maps", []) if isinstance(m, str)],
            )
        )
    return boundaries


def parse_link_group(value: str) -> Boundary:
    if "=" not in value:
        raise ArtifactError(f"Malformed --link-group '{value}': expected NAME=path1,path2")
    spec, _, paths_text = value.partition("=")
    parts = spec.split(":")
    name = parts[0]
    layer = parts[1] if len(parts) > 1 and parts[1] else None
    arch = parts[2] if len(parts) > 2 and parts[2] else None
    paths = [Path(item.strip()) for item in paths_text.split(",") if item.strip()]
    if not name or not paths:
        raise ArtifactError(f"Malformed --link-group '{value}'")
    return Boundary(name, "link", paths, layer=layer, arch=arch, evaluated=True)


def _is_kernel_private_path(label: str, markers: list[str]) -> bool:
    norm = normalize_path(label)
    for marker in markers:
        marker_norm = normalize_path(marker)
        if norm.endswith(marker_norm) or marker_norm in norm:
            return True
    if KERNEL_PRIVATE_RE.search(norm):
        return True
    return False


def _is_weak_allowed(label: str, markers: list[str]) -> bool:
    norm = normalize_path(label)
    return any(normalize_path(marker) in norm for marker in markers)


def _source_member_label(entry: SymbolEntry) -> str:
    return entry.label


def audit_symbols_for_boundary(
    boundary: Boundary,
    infos: list[ArtifactInfo],
    audit_policy: dict,
    report: Report,
) -> None:
    runtime_symbols = set(audit_policy["runtime_symbols"])
    compiler_helpers = set(audit_policy["compiler_helpers"])
    hosted_symbols = set(audit_policy["hosted_libc_symbols"])
    markers = audit_policy.get("kernel_private_runtime_path_markers", [])
    weak_markers = audit_policy.get("weak_fallback_allowed_path_markers", [])
    linker_script_symbols = set(audit_policy.get("linker_script_symbols", []))

    strong: dict[str, list[SymbolEntry]] = {}
    weak: dict[str, list[SymbolEntry]] = {}
    undefined: dict[str, list[SymbolEntry]] = {}
    weak_undefined: dict[str, list[SymbolEntry]] = {}
    defined_any: set[str] = set()
    summary_start = len(report.violations)

    for info in infos:
        for entry in info.symbols:
            if entry.kind == "strong":
                strong.setdefault(entry.symbol, []).append(entry)
                defined_any.add(entry.symbol)
            elif entry.kind == "weak":
                weak.setdefault(entry.symbol, []).append(entry)
                defined_any.add(entry.symbol)
            elif entry.kind == "undefined":
                undefined.setdefault(entry.symbol, []).append(entry)
            elif entry.kind == "weak-undefined":
                weak_undefined.setdefault(entry.symbol, []).append(entry)

    # Unexpected weak fallbacks are visible even in an object inventory.
    hosted_boundary = boundary.hosted or boundary.layer in {"hosted_tests", "host_tools"}
    if not hosted_boundary:
        for symbol, entries in sorted(weak.items()):
            # Compiler helpers may be weak in architecture runtime files; only
            # runtime ownership symbols must have one approved strong/adapter owner.
            if symbol not in runtime_symbols:
                continue
            for entry in entries:
                if _is_weak_allowed(entry.label, weak_markers):
                    continue
                report.violations.append(
                    Violation(
                        "unexpected-weak-fallback",
                        boundary.name,
                        normalize_path(entry.label),
                        symbol,
                        "weak definition of a runtime primitive is not an approved runtime adapter",
                    )
                )

    # Kernel-private string implementation linked into a non-kernel target.
    if boundary.layer is not None and boundary.layer != "kernel" and not hosted_boundary:
        for info in infos:
            if _is_kernel_private_path(info.label, markers):
                report.violations.append(
                    Violation(
                        "kernel-private-runtime-linked",
                        boundary.name,
                        normalize_path(info.label),
                        "",
                        f"kernel-private string implementation is linked into layer '{boundary.layer}'",
                    )
                )

    if boundary.evaluated:
        # Duplicate strong definitions inside one intended link.
        for symbol, entries in sorted(strong.items()):
            labels = sorted({entry.label for entry in entries})
            if len(labels) > 1:
                report.violations.append(
                    Violation(
                        "duplicate-strong-symbol",
                        boundary.name,
                        ", ".join(normalize_path(label) for label in labels),
                        symbol,
                        "conflicting strong definitions inside one intended link boundary",
                    )
                )

        for symbol, entries in sorted(undefined.items()):
            if symbol in defined_any:
                # The symbol is defined by another member of the same boundary.
                continue
            if symbol in linker_script_symbols:
                # Linker scripts can leave a DEFINED() probe as an undefined
                # symbol-table entry although the link itself is resolved.
                continue
            artifact_label = normalize_path(entries[0].label)
            if symbol in runtime_symbols:
                rule = "missing-runtime-symbol"
                message = "runtime primitive is unresolved at the native link boundary"
            elif symbol in compiler_helpers:
                rule = "missing-compiler-helper"
                message = "compiler-generated runtime helper is unresolved at the link boundary"
            elif symbol in hosted_symbols:
                if hosted_boundary:
                    continue
                rule = "illegal-hosted-libc-dependency"
                message = "hosted libc symbol is unresolved in a native/freestanding link boundary"
            elif hosted_boundary:
                continue
            else:
                rule = "unresolved-symbol"
                message = "symbol is unresolved at a freestanding/native link boundary"
            report.violations.append(
                Violation(rule, boundary.name, artifact_label, symbol, message)
            )

    report.boundaries.append({
        "name": boundary.name,
        "kind": boundary.kind,
        "evaluated": boundary.evaluated,
        "layer": boundary.layer,
        "arch": boundary.arch,
        "hosted": hosted_boundary,
        "artifacts": [normalize_path(info.label) for info in infos],
        "strong_defined": sorted(strong),
        "weak_defined": sorted(weak),
        "undefined_symbols": sorted(undefined),
        "weak_undefined_symbols": sorted(weak_undefined),
        "unresolved_inventory": sorted(set(undefined) - defined_any),
        "violations": len(report.violations) - summary_start,
    })


def parse_linker_map(text: str) -> dict:
    loaded_members = sorted(set(
        normalize_path(match.group(0).strip("'\""))
        for match in re.finditer(r"[^\s'\"`()]+\.(?:o|obj|a)(?:\[[^\]]+\])?", text)
    ))
    # GNU ld map lines that assign a symbol to an input section:
    #   0x0000000000001234   memcpy   0x...   path/to/string.o
    symbol_defs: dict[str, set[str]] = {}
    pattern = re.compile(
        r"^\s*0x[0-9a-fA-F]+\s+([A-Za-z_.$][A-Za-z0-9_.$@]*)\s+0x[0-9a-fA-F]+\s+(\S+\.(?:o|obj|a)(?:\[[^\]]+\])?)\s*$"
    )
    for line in text.splitlines():
        match = pattern.match(line)
        if match:
            symbol_defs.setdefault(match.group(1), set()).add(normalize_path(match.group(2)))
    hosted_members = sorted(
        member for member in loaded_members
        if re.search(r"(^|/)(libc\.a|libc\.so(\.\d+)?|crt\w*\.o|[^/]*/libc-\w+\.so(\.\d+)?)$", member)
        or "/sysroot/" in member and "libc" in member
    )
    return {
        "loaded_members": loaded_members,
        "symbol_definition_sources": {k: sorted(v) for k, v in sorted(symbol_defs.items())},
        "hosted_members": hosted_members,
    }


def audit_linker_map(
    map_path: Path,
    boundary_name: str,
    target_layer: str | None,
    audit_policy: dict,
    report: Report,
) -> None:
    try:
        text = map_path.read_text(encoding="utf-8", errors="ignore")
    except OSError as exc:
        report.blocked_reasons.append(f"Cannot read linker map '{map_path}': {exc}")
        return
    parsed = parse_linker_map(text)
    violations_before = len(report.violations)
    hosted_boundary = target_layer in {"hosted_tests", "host_tools"}
    markers = audit_policy.get("kernel_private_runtime_path_markers", [])
    if not hosted_boundary:
        for member in parsed["loaded_members"]:
            if _is_kernel_private_path(member, markers) and target_layer not in {None, "kernel"}:
                report.violations.append(
                    Violation(
                        "kernel-private-runtime-linked",
                        boundary_name,
                        member,
                        "",
                        f"linker map shows kernel-private string object in layer '{target_layer}'",
                    )
                )
        for member in parsed["hosted_members"]:
            report.violations.append(
                Violation(
                    "illegal-hosted-libc-dependency",
                    boundary_name,
                    member,
                    "",
                    "linker map shows a hosted libc object or library in a native/freestanding link",
                )
            )
        for symbol, sources in parsed["symbol_definition_sources"].items():
            if len(sources) > 1:
                report.violations.append(
                    Violation(
                        "duplicate-strong-symbol",
                        boundary_name,
                        ", ".join(sources),
                        symbol,
                        "linker map shows multiple input members for one symbol",
                    )
                )
    parsed["violations"] = len(report.violations) - violations_before
    parsed["map"] = normalize_path(map_path)
    report.map_reports.append(parsed)


def build_report(
    report: Report,
    policy_path: Path,
) -> dict:
    if report.blocked_reasons:
        status = "BLOCKED"
        exit_code = EXIT_BLOCKED
    elif report.violations:
        status = "FAIL"
        exit_code = EXIT_FAIL
    elif not report.artifacts_checked and not report.map_reports:
        status = "NOT_RUN"
        exit_code = EXIT_BLOCKED
        report.blocked_reasons.append("no artifacts or linker maps were provided")
    else:
        status = "PASS"
        exit_code = EXIT_PASS
    report.status = status
    data = {
        "tool": TOOL_NAME,
        "schema_version": SCHEMA_VERSION,
        "policy": normalize_path(Path(policy_path)),
        "status": status,
        "artifacts_checked": sorted(report.artifacts_checked),
        "blocked_reasons": sorted(set(report.blocked_reasons)),
        "notes": sorted(report.notes),
        "violations": sorted(
            (v.as_dict() for v in report.violations),
            key=lambda item: (item["boundary"], item["rule"], item["artifact"], item["symbol"], item["message"]),
        ),
        "boundaries": sorted(report.boundaries, key=lambda item: item["name"]),
        "linker_maps": sorted(report.map_reports, key=lambda item: item.get("map", "")),
    }
    return data, exit_code


def format_text(data: dict) -> str:
    lines = [
        "Native Artifact and Symbol Audit (BH-BUILD-P0-009)",
        f"Status: {data['status']}",
        f"Artifacts checked: {len(data['artifacts_checked'])}",
        f"Link boundaries: {len(data['boundaries'])}",
        f"Violations: {len(data['violations'])}",
    ]
    for reason in data["blocked_reasons"]:
        lines.append(f"[BLOCKED] {reason}")
    for note in data["notes"]:
        lines.append(f"[NOTICE] {note}")
    for violation in data["violations"]:
        symbol = f" symbol={violation['symbol']}" if violation["symbol"] else ""
        lines.append(
            f"[VIOLATION] {violation['rule']} boundary={violation['boundary']} "
            f"artifact={violation['artifact']}{symbol} :: {violation['message']}"
        )
    for boundary in data["boundaries"]:
        lines.append(
            f"[BOUNDARY] {boundary['name']} evaluated={boundary['evaluated']} "
            f"artifacts={len(boundary['artifacts'])} undefined={len(boundary['undefined_symbols'])} "
            f"violations={boundary['violations']}"
        )
    return "\n".join(lines) + "\n"


def run_audit(
    artifact_inputs: list[str],
    *,
    policy_path: Path,
    manifest_paths: list[Path] | None = None,
    link_groups: list[Boundary] | None = None,
    map_paths: list[Path] | None = None,
    target_layer: str | None = None,
    target_arch: str | None = None,
    hosted: bool = False,
    independent_boundaries: bool = False,
    require_link_closure: bool = False,
    map_target_layer: str | None = None,
) -> tuple[dict, int]:
    report = Report()
    try:
        policy_data = json.loads(policy_path.read_text(encoding="utf-8"))
        audit_policy = policy_data["artifact_audit"]
    except (OSError, UnicodeError, json.JSONDecodeError, KeyError) as exc:
        report.blocked_reasons.append(f"Cannot read audit policy '{policy_path}': {exc}")
        data, code = build_report(report, policy_path)
        return data, code

    nm_tool = find_tool("nm", "llvm-nm")
    readelf_tool = find_tool("readelf", "llvm-readelf")
    if nm_tool is None:
        report.blocked_reasons.append("Neither 'nm' nor 'llvm-nm' is available")
    if readelf_tool is None:
        report.blocked_reasons.append("Neither 'readelf' nor 'llvm-readelf' is available")
    if nm_tool is None or readelf_tool is None:
        data, code = build_report(report, policy_path)
        return data, code

    boundaries: list[Boundary] = []
    missing: list[str] = []

    # Expand direct artifact arguments.
    direct_files: list[Path] = []
    for raw in artifact_inputs:
        path = Path(raw)
        if not path.exists():
            missing.append(f"Artifact does not exist: {raw}")
            continue
        if path.is_dir():
            direct_files.extend(sorted(
                child for child in path.iterdir()
                if child.is_file() and child.suffix.lower() in {".o", ".obj", ".a", ".elf", ".out"}
            ))
        else:
            direct_files.append(path)

    for path in direct_files:
        kind = artifact_kind(path)
        if kind == "elf":
            boundaries.append(Boundary(
                name=normalize_path(path),
                kind="executable",
                artifacts=[path],
                layer=target_layer,
                arch=target_arch,
                hosted=hosted,
                evaluated=True,
            ))
        elif independent_boundaries:
            boundaries.append(Boundary(
                name=normalize_path(path),
                kind=kind,
                artifacts=[path],
                layer=target_layer,
                arch=target_arch,
                hosted=hosted,
                evaluated=False,
            ))
        else:
            boundaries.append(Boundary(
                name="(loose objects)",
                kind="link",
                artifacts=[path],
                layer=target_layer,
                arch=target_arch,
                hosted=hosted,
                evaluated=require_link_closure,
            ))

    # Merge loose object/archive boundaries unless independent boundaries were requested.
    if not independent_boundaries:
        loose = [b for b in boundaries if b.name == "(loose objects)"]
        if loose:
            boundaries = [b for b in boundaries if b.name != "(loose objects)"]
            merged_paths: list[Path] = []
            for b in loose:
                merged_paths.extend(b.artifacts)
            boundaries.append(Boundary(
                name="(loose objects)",
                kind="link",
                artifacts=merged_paths,
                layer=target_layer,
                arch=target_arch,
                hosted=hosted,
                evaluated=require_link_closure,
            ))

    for manifest in manifest_paths or []:
        try:
            boundaries.extend(load_manifest(manifest))
        except ArtifactError as exc:
            report.blocked_reasons.append(str(exc))
    boundaries.extend(link_groups or [])

    if not boundaries and not map_paths:
        if missing:
            report.blocked_reasons.extend(missing)
        else:
            report.blocked_reasons.append("No artifact inputs or manifests were provided")
        data, code = build_report(report, policy_path)
        return data, code

    for boundary in boundaries:
        infos: list[ArtifactInfo] = []
        for artifact in boundary.artifacts:
            if not artifact.exists():
                missing.append(f"Artifact in boundary '{boundary.name}' does not exist: {artifact}")
                continue
            label = normalize_path(artifact)
            kind = artifact_kind(artifact)
            report.artifacts_checked.append(label)
            info = ArtifactInfo(path=artifact, label=label, kind=kind)
            try:
                info.symbols = audit_nm(artifact, nm_tool)
            except ToolUnavailable as exc:
                report.blocked_reasons.append(str(exc))
            except ToolOutputError as exc:
                report.violations.append(
                    Violation("malformed-tool-output", boundary.name, label, "", str(exc))
                )
            if kind == "elf":
                try:
                    info.architecture = audit_readelf_header(artifact, readelf_tool)
                except ToolUnavailable as exc:
                    report.blocked_reasons.append(str(exc))
                except ToolOutputError as exc:
                    report.violations.append(
                        Violation("malformed-tool-output", boundary.name, label, "", str(exc))
                    )
                else:
                    expected = boundary.arch or target_arch
                    if expected and not machine_matches_arch(
                        info.architecture.get("machine", ""),
                        info.architecture.get("class", ""),
                        expected,
                        audit_policy,
                    ):
                        report.violations.append(
                            Violation(
                                "architecture-mismatch",
                                boundary.name,
                                label,
                                "",
                                f"ELF machine '{info.architecture.get('machine')}' "
                                f"({info.architecture.get('class')}) does not match expected '{expected}'",
                            )
                        )
            elif kind in {"object", "archive"} and boundary.arch or kind in {"object", "archive"} and target_arch:
                # readelf works on relocatable ELF objects; archives are skipped.
                if kind == "object":
                    try:
                        info.architecture = audit_readelf_header(artifact, readelf_tool)
                    except ToolUnavailable as exc:
                        report.blocked_reasons.append(str(exc))
                    except ToolOutputError as exc:
                        report.violations.append(
                            Violation("malformed-tool-output", boundary.name, label, "", str(exc))
                        )
                    else:
                        expected = boundary.arch or target_arch
                        if expected and not machine_matches_arch(
                            info.architecture.get("machine", ""),
                            info.architecture.get("class", ""),
                            expected,
                            audit_policy,
                        ):
                            report.violations.append(
                                Violation(
                                    "architecture-mismatch",
                                    boundary.name,
                                    label,
                                    "",
                                    f"ELF machine '{info.architecture.get('machine')}' "
                                    f"({info.architecture.get('class')}) does not match expected '{expected}'",
                                )
                            )
            infos.append(info)

        if infos:
            audit_symbols_for_boundary(boundary, infos, audit_policy, report)
            if any(info.architecture for info in infos):
                for item in report.boundaries:
                    if item["name"] == boundary.name:
                        item["architecture"] = [info.architecture for info in infos if info.architecture]
                        break

        for map_file in boundary.map_files:
            if not map_file.exists():
                missing.append(f"Linker map for boundary '{boundary.name}' does not exist: {map_file}")
                continue
            audit_linker_map(map_file, boundary.name, boundary.layer, audit_policy, report)

    for map_path in map_paths or []:
        if not map_path.exists():
            missing.append(f"Linker map does not exist: {map_path}")
            continue
        audit_linker_map(
            map_path,
            normalize_path(map_path),
            map_target_layer or target_layer,
            audit_policy,
            report,
        )

    if missing:
        report.blocked_reasons.extend(missing)

    data, code = build_report(report, policy_path)
    return data, code


def build_parser() -> argparse.ArgumentParser:
    default_root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("artifacts", nargs="*", help="Object, archive, ELF executable or directory paths")
    parser.add_argument("--policy", type=Path, default=default_root / DEFAULT_POLICY)
    parser.add_argument("--manifest", type=Path, action="append", default=[])
    parser.add_argument("--link-group", action="append", default=[])
    parser.add_argument("--map", dest="maps", type=Path, action="append", default=[])
    parser.add_argument("--target-layer", default=None)
    parser.add_argument("--map-target-layer", default=None)
    parser.add_argument("--arch", default=None)
    parser.add_argument("--hosted", action="store_true")
    parser.add_argument("--independent-boundaries", action="store_true")
    parser.add_argument("--require-link-closure", action="store_true")
    parser.add_argument("--format", choices=["text", "json"], default="text")
    parser.add_argument("--json", action="store_true")
    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    try:
        groups = [parse_link_group(item) for item in args.link_group]
    except ArtifactError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return EXIT_BLOCKED
    data, code = run_audit(
        args.artifacts,
        policy_path=args.policy.resolve(),
        manifest_paths=[p.resolve() for p in args.manifest],
        link_groups=groups,
        map_paths=[p.resolve() for p in args.maps],
        target_layer=args.target_layer,
        target_arch=args.arch,
        hosted=args.hosted,
        independent_boundaries=args.independent_boundaries,
        require_link_closure=args.require_link_closure,
        map_target_layer=args.map_target_layer,
    )
    if args.format == "json" or args.json:
        print(json.dumps(data, indent=2, sort_keys=True, ensure_ascii=True))
    else:
        sys.stdout.write(format_text(data))
    return code


if __name__ == "__main__":
    sys.exit(main())
