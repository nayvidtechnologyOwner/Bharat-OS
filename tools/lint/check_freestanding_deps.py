#!/usr/bin/env python3
"""Freestanding dependency, header-shadowing and runtime-ownership checker.

This tool implements the static part of BH-BUILD-P0-009.  It extends the
existing layer-reference checks instead of duplicating them:

* hosted and POSIX header dependencies in production code;
* unauthorized kernel-private includes;
* compile-metadata based header resolution (compile_commands.json, depfiles,
  preprocessor include traces and the CMake File API);
* ownership of authoritative string/memory definitions, weak fallbacks,
  manual extern declarations and generic string implementation files.

The policy is data-driven and lives in
``tools/lint/policies/freestanding_runtime_ownership.json``.
"""

from __future__ import annotations

import argparse
import fnmatch
import json
import os
import posixpath
import re
import sys
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path
from typing import Iterable

TOOL_NAME = "check_freestanding_deps"
SCHEMA_VERSION = 1
DEFAULT_POLICY = "tools/lint/policies/freestanding_runtime_ownership.json"
DEFAULT_BASELINE = "tools/lint/baselines/freestanding_deps.txt"

EXIT_OK = 0
EXIT_VIOLATIONS = 1
EXIT_BLOCKED = 2

EXCLUDED_DIRS = {".git", "build", "out", "node_modules", "third_party", "external", "ext"}
CODE_SUFFIXES = (".c", ".h", ".cc", ".cpp", ".hpp")
BASELINE_FIELDS = 5

INCLUDE_RE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]')
HOSTED_HEADER_FALLBACKS = (
    "string.h",
    "stdlib.h",
    "stdio.h",
    "unistd.h",
    "time.h",
    "errno.h",
    "assert.h",
    "ctype.h",
    "inttypes.h",
)
KNOWN_RULES = {
    "hosted-header",
    "kernel-private-include",
    "header-shadowing",
    "hosted-header-resolution",
    "test-header-include",
    "duplicate-string-implementation-file",
    "duplicate-runtime-definition",
    "unauthorized-weak-fallback",
    "manual-extern-declaration",
    "kernel-private-string-source-compiled",
    "shared-string-source-compiled",
    "malformed-baseline-entry",
    "stale-baseline-entry",
}


class PolicyError(Exception):
    """Raised when the machine-readable policy is missing or malformed."""


class MetadataError(Exception):
    """Raised when requested compiler or CMake metadata cannot be read."""


@dataclass(frozen=True)
class Violation:
    rule: str
    file: str
    line: int
    context: str
    include: str
    detail: str = ""
    resolved: str = ""
    target: str = ""

    def baseline_key(self) -> str:
        return f"{self.rule}|{self.file}|{self.line}|{self.context}|{self.include}"

    def as_dict(self) -> dict:
        return {
            "rule": self.rule,
            "file": self.file,
            "line": self.line,
            "context": self.context,
            "include": self.include,
            "detail": self.detail,
            "resolved": self.resolved,
            "target": self.target,
        }


@dataclass
class ScanResult:
    violations: list[Violation] = field(default_factory=list)
    files_scanned: int = 0
    metadata_status: str = "NOT_RUN"
    metadata_reasons: list[str] = field(default_factory=list)


def normalize_path(value: str | os.PathLike[str]) -> str:
    """Normalize a POSIX or Windows path to a repository-style POSIX path."""
    text = str(value).strip().replace("\\", "/")
    if not text:
        return text
    drive = ""
    if len(text) >= 2 and text[1] == ":" and text[0].isalpha():
        drive = text[0].lower() + ":"
        text = text[2:]
    normalized = posixpath.normpath(text)
    if normalized.startswith("./"):
        normalized = normalized[2:]
    if normalized == ".":
        normalized = ""
    return drive + normalized


def load_policy(path: Path) -> dict:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, json.JSONDecodeError) as exc:
        raise PolicyError(f"Cannot read policy '{path}': {exc}") from exc
    if not isinstance(data, dict):
        raise PolicyError(f"Policy '{path}' must be a JSON object")
    for key in ("contexts", "runtime_ownership", "artifact_audit", "approved_standard_headers"):
        if key not in data:
            raise PolicyError(f"Policy '{path}' is missing '{key}'")
    return data


class PolicyView:
    def __init__(self, data: dict):
        self.data = data
        self.contexts = {item["name"]: item for item in data["contexts"]}
        self.context_order = sorted(
            data["contexts"], key=lambda item: max((len(r) for r in item["roots"]), default=0), reverse=True
        )
        self.overrides = sorted(
            data.get("path_overrides", []),
            key=lambda item: len(normalize_path(item["prefix"])),
            reverse=True,
        )
        self.hosted_globs = data.get("hosted_path_globs", [])
        self.approved_headers = set(data["approved_standard_headers"])
        self.compiler_headers = set(data.get("freestanding_compiler_headers", []))
        self.hosted_only = set(data.get("hosted_only_headers", []))
        self.kernel_private_prefixes = tuple(data.get("kernel_private_include_prefixes", []))
        self.standard_root = normalize_path(data["approved_standard_header_root"]).rstrip("/")

    def context_for(self, relpath: str) -> tuple[str, dict]:
        rel = normalize_path(relpath)
        for override in self.overrides:
            prefix = normalize_path(override["prefix"]).rstrip("/") + "/"
            if rel.startswith(prefix):
                ctx = dict(self.contexts.get(override["context"], {
                    "name": override["context"],
                    "freestanding": False,
                    "allow_standard_headers": override.get("allow_standard_headers", True),
                    "allow_hosted_only_headers": override.get("allow_hosted_only_headers", False),
                    "allow_kernel_private_includes": override.get("allow_kernel_private_includes", False),
                }))
                for key in ("allow_standard_headers", "allow_hosted_only_headers", "allow_kernel_private_includes"):
                    if key in override:
                        ctx[key] = override[key]
                ctx["name"] = override["context"]
                return override["context"], ctx
        basename = posixpath.basename(rel)
        for pattern in self.hosted_globs:
            pat = normalize_path(pattern)
            if fnmatch.fnmatchcase(rel, pat) or ("/" not in pat and fnmatch.fnmatchcase(basename, pat)):
                ctx = dict(self.contexts["hosted_tests"])
                return "hosted_tests", ctx
        for item in self.context_order:
            for root in item["roots"]:
                prefix = normalize_path(root).rstrip("/") + "/"
                if rel.startswith(prefix):
                    return item["name"], dict(item)
        return "unclassified", {
            "name": "unclassified",
            "freestanding": False,
            "allow_standard_headers": True,
            "allow_hosted_only_headers": False,
            "allow_kernel_private_includes": False,
        }


def strip_comments(text: str, strip_strings: bool = False) -> str:
    """Remove C comments (and optionally string literals) but keep newlines."""
    out: list[str] = []
    i = 0
    n = len(text)
    state = "code"
    quote = ""
    while i < n:
        ch = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if state == "code":
            if ch == "/" and nxt == "/":
                state = "line-comment"
                i += 2
                continue
            if ch == "/" and nxt == "*":
                state = "block-comment"
                out.append("  ")
                i += 2
                continue
            if ch in ('"', "'"):
                quote = ch
                state = "string"
                out.append(" " if strip_strings else ch)
                i += 1
                continue
            out.append(ch)
            i += 1
            continue
        if state == "line-comment":
            if ch == "\n":
                out.append("\n")
                state = "code"
            else:
                out.append(" ")
            i += 1
            continue
        if state == "block-comment":
            if ch == "*" and nxt == "/":
                out.append("  ")
                i += 2
                state = "code"
                continue
            out.append("\n" if ch == "\n" else " ")
            i += 1
            continue
        # string state
        if ch == "\\" and i + 1 < n:
            out.append("  " if strip_strings else text[i:i + 2])
            i += 2
            continue
        if ch == quote:
            state = "code"
            out.append(" " if strip_strings else ch)
            i += 1
            continue
        if ch == "\n":
            out.append("\n")
            state = "code"
            i += 1
            continue
        out.append(" " if strip_strings else ch)
        i += 1
    return "".join(out)


def parse_includes(text: str, relpath: str) -> list[tuple[int, str, bool, str]]:
    """Return (line, include, quoted, kind) for real include directives."""
    cleaned = strip_comments(text, strip_strings=False)
    includes: list[tuple[int, str, bool, str]] = []
    for line_no, line in enumerate(cleaned.splitlines(), start=1):
        match = INCLUDE_RE.match(line)
        if not match:
            continue
        quoted = match.group(1) == '"'
        target = normalize_path(match.group(2))
        includes.append((line_no, target, quoted, relpath))
    return includes


def is_host_disk_path(path_text: str) -> bool:
    norm = normalize_path(path_text)
    if norm.startswith("/usr/include/") or norm.startswith("/usr/local/include/"):
        return True
    if norm.startswith("/usr/lib/gcc/") and "/include/" in norm:
        return True
    if re.match(r"^[a-z]:/", norm) and not norm.startswith("$"):
        # A Windows absolute path is handled by the caller when it knows the
        # repository root.  Treat it as host unless under the root.
        return True
    return False


def resolve_within_repo(repo_root: Path, maybe_path: str) -> tuple[str | None, str]:
    """Return (repo-relative path or None, normalized absolute path)."""
    root = os.path.normpath(str(repo_root))
    candidate = maybe_path
    if not os.path.isabs(candidate):
        candidate = os.path.join(root, candidate.replace("/", os.sep))
    absolute = os.path.normpath(candidate)
    try:
        common = os.path.commonpath([root, absolute])
    except ValueError:
        return None, normalize_path(absolute)
    if common != root:
        return None, normalize_path(absolute)
    rel = os.path.relpath(absolute, root)
    return normalize_path(rel), normalize_path(absolute)


def is_under(relpath: str, prefix: str) -> bool:
    prefix = normalize_path(prefix).rstrip("/") + "/"
    return normalize_path(relpath).startswith(prefix)


def _header_rule(
    policy: PolicyView,
    *,
    source_rel: str,
    context_name: str,
    ctx: dict,
    include: str,
    line: int,
    quoted: bool,
    resolved_rel: str | None,
    resolved_abs: str | None,
    host_resolution: bool = False,
    target: str = "",
) -> Violation | None:
    header = normalize_path(include)
    basename = posixpath.basename(header)

    if header in policy.compiler_headers:
        return None

    # Kernel-private include resolution (angle path or resolved file path).
    looks_kernel_private = header.startswith(policy.kernel_private_prefixes) or (
        resolved_rel is not None
        and (resolved_rel.startswith("core/kernel/include/") or resolved_rel.startswith("core/kernel/src/"))
    )
    if looks_kernel_private:
        if not ctx.get("allow_kernel_private_includes", False):
            return Violation(
                "kernel-private-include",
                source_rel,
                line,
                context_name,
                header,
                detail="kernel-private include is not authorized for this layer",
                resolved=resolved_rel or resolved_abs or header,
                target=target,
            )
        return None

    # Relative or absolute resolution into a test-only directory.
    if resolved_rel is not None and (
        is_under(resolved_rel, "quality/tests") or "/tests/" in f"/{resolved_rel}"
    ):
        if context_name not in {"hosted_tests", "host_tools", "authorized_third_party"}:
            return Violation(
                "test-header-include",
                source_rel,
                line,
                context_name,
                header,
                detail="production code resolves a header from a test-only directory",
                resolved=resolved_rel,
                target=target,
            )

    is_approved = header in policy.approved_headers
    is_hosted_only = header in policy.hosted_only

    if host_resolution:
        allowed_host = bool(ctx.get("allow_hosted_only_headers", False))
        if allowed_host:
            return None
        rule = "header-shadowing" if is_approved else "hosted-header-resolution"
        detail = (
            "standard header resolves to the host libc instead of the BharatLibC header"
            if is_approved
            else "hosted or POSIX header resolves to the host libc"
        )
        return Violation(
            rule,
            source_rel,
            line,
            context_name,
            header,
            detail=detail,
            resolved=resolved_rel or resolved_abs or f"/usr/include/{header}",
            target=target,
        )

    if is_approved:
        if not ctx.get("allow_standard_headers", False):
            return Violation(
                "hosted-header",
                source_rel,
                line,
                context_name,
                header,
                detail=f"standard header is not approved for freestanding layer '{context_name}'",
                resolved=resolved_rel or resolved_abs or "",
                target=target,
            )
        if resolved_rel is not None:
            expected = f"{policy.standard_root}/{header}"
            if resolved_rel != expected and not resolved_rel.endswith("/" + header):
                # A local file with the same name shadows the approved header.
                return Violation(
                    "header-shadowing",
                    source_rel,
                    line,
                    context_name,
                    header,
                    detail=f"header shadows approved BharatLibC header '{expected}'",
                    resolved=resolved_rel,
                    target=target,
                )
            if resolved_rel != expected:
                return Violation(
                    "header-shadowing",
                    source_rel,
                    line,
                    context_name,
                    header,
                    detail=f"header does not resolve to approved BharatLibC header '{expected}'",
                    resolved=resolved_rel,
                    target=target,
                )
        return None

    if is_hosted_only or (basename.endswith(".h") and header in HOSTED_HEADER_FALLBACKS):
        if not ctx.get("allow_hosted_only_headers", False):
            return Violation(
                "hosted-header",
                source_rel,
                line,
                context_name,
                header,
                detail=f"hosted or POSIX header is not authorized in layer '{context_name}'",
                resolved=resolved_rel or resolved_abs or "",
                target=target,
            )
        return None

    # A local quoted header with an approved standard-header name shadows it.
    if quoted and resolved_rel is not None and basename in policy.approved_headers:
        expected = f"{policy.standard_root}/{header}"
        if resolved_rel != expected and ctx.get("allow_standard_headers", False):
            return Violation(
                "header-shadowing",
                source_rel,
                line,
                context_name,
                header,
                detail=f"local quoted include shadows approved header '{expected}'",
                resolved=resolved_rel,
                target=target,
            )
    return None


def _scan_tree(repo_root: Path, policy: PolicyView, enabled: set[str]) -> tuple[list[Violation], int, list[str]]:
    violations: list[Violation] = []
    files_scanned = 0
    code_paths: list[tuple[Path, str]] = []
    cmake_paths: list[tuple[Path, str]] = []

    for root, dirs, files in os.walk(repo_root):
        dirs[:] = sorted(d for d in dirs if d not in EXCLUDED_DIRS and not d.startswith("build-"))
        for name in sorted(files):
            path = Path(root) / name
            rel = normalize_path(path.relative_to(repo_root))
            if name.endswith(CODE_SUFFIXES):
                code_paths.append((path, rel))
            elif name == "CMakeLists.txt":
                cmake_paths.append((path, rel))

    ownership = policy.data["runtime_ownership"]
    critical = set(ownership["critical_symbols"])
    definitions_by_path = {
        normalize_path(item["path"]): item for item in ownership.get("definitions", [])
    }
    allow_full = set(normalize_path(p) for p in ownership.get("generic_string_file_allowlist", []))
    arch_globs = [normalize_path(p) for p in ownership.get("arch_backend_globs", [])]
    weak_allowed = set(normalize_path(p) for p in ownership.get("weak_allowed_paths", []))

    def matches_glob(rel: str, patterns: Iterable[str]) -> bool:
        return any(fnmatch.fnmatchcase(rel, pattern) for pattern in patterns)

    sym_alt = "|".join(sorted(re.escape(s) for s in critical))
    definition_re = re.compile(
        r"(?m)^[ \t]*(?P<prefix>(?:[A-Za-z_][A-Za-z0-9_]*[ \t]+|\*[ \t]*|__attribute__\s*\(\([^)]*\)\)[ \t]*)*)"
        r"(?P<sym>" + sym_alt + r")[ \t]*\([^;{}()]*\)[ \t\r\n]*"
        r"(?P<suffix>(?:__attribute__\s*\(\([^)]*\)\)[ \t]*)?)\{"
    )
    manual_decl_re = re.compile(
        r"(?m)^[ \t]*(?:extern[ \t]+)?(?:const[ \t]+)?"
        r"(?:void|char|int|size_t|unsigned[ \t]+char|long)[ \t*]+"
        r"(?P<sym>" + sym_alt + r")[ \t]*\([^;{}]*\)[ \t]*"
        r"(?:__attribute__\s*\(\([^)]*\)\)[ \t]*)?;"
    )
    pragma_weak_re = re.compile(r"(?m)^[ \t]*#[ \t]*pragma[ \t]+weak[ \t]+(?P<sym>[A-Za-z_][A-Za-z0-9_]*)")

    for path, rel in code_paths:
        files_scanned += 1
        context_name, ctx = policy.context_for(rel)
        try:
            text = path.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue

        if "headers" in enabled:
            for line_no, include, quoted, _ in parse_includes(text, rel):
                resolved_rel = None
                resolved_abs = None
                if quoted:
                    candidate = posixpath.normpath(posixpath.join(posixpath.dirname(rel), include))
                    if (repo_root / candidate).exists():
                        resolved_rel = normalize_path(candidate)
                # Direct local shadow check even without build metadata.
                violation = _header_rule(
                    policy,
                    source_rel=rel,
                    context_name=context_name,
                    ctx=ctx,
                    include=include,
                    line=line_no,
                    quoted=quoted,
                    resolved_rel=resolved_rel,
                    resolved_abs=resolved_abs,
                )
                if violation:
                    violations.append(violation)

        # Duplicate generic string implementation files.
        if "ownership" in enabled and posixpath.basename(rel) in {"string.c", "string.h"}:
            if rel not in allow_full and context_name not in {"hosted_tests", "host_tools", "authorized_third_party"}:
                if not rel.startswith("tools/lint/fixtures/"):
                    violations.append(
                        Violation(
                            "duplicate-string-implementation-file",
                            rel,
                            1,
                            context_name,
                            posixpath.basename(rel),
                            detail="generic string implementation file is not on the authoritative allowlist",
                        )
                    )

        if "ownership" not in enabled or context_name in {"hosted_tests", "host_tools", "authorized_third_party"}:
            continue

        code_only = strip_comments(text, strip_strings=True)
        pragma_weaks = {m.group("sym") for m in pragma_weak_re.finditer(code_only)}
        lines = code_only.splitlines()

        for match in definition_re.finditer(code_only):
            symbol = match.group("sym")
            line_no = code_only.count("\n", 0, match.start()) + 1
            prefix = match.group("prefix")
            suffix = match.group("suffix")
            window = "\n".join(lines[max(0, line_no - 4):line_no])
            weak = "weak" in prefix or "weak" in suffix or symbol in pragma_weaks or re.search(
                r"__attribute__\s*\(\([^)]*weak", window
            ) is not None
            allowed_def = definitions_by_path.get(rel)
            if allowed_def and (not allowed_def.get("symbols") or symbol in allowed_def["symbols"]):
                if weak and rel not in weak_allowed and not allowed_def.get("weak_allowed"):
                    violations.append(
                        Violation(
                            "unauthorized-weak-fallback",
                            rel,
                            line_no,
                            context_name,
                            symbol,
                            detail="weak fallback is not approved at this authoritative location",
                        )
                    )
                continue
            if matches_glob(rel, arch_globs):
                continue
            if weak:
                violations.append(
                    Violation(
                        "unauthorized-weak-fallback",
                        rel,
                        line_no,
                        context_name,
                        symbol,
                        detail="weak fallback for a critical runtime primitive is not authorized",
                    )
                )
            else:
                violations.append(
                    Violation(
                        "duplicate-runtime-definition",
                        rel,
                        line_no,
                        context_name,
                        symbol,
                        detail="conflicting production definition of a critical runtime primitive",
                    )
                )

        if rel.endswith((".c", ".cc", ".cpp")):
            for match in manual_decl_re.finditer(code_only):
                line_no = code_only.count("\n", 0, match.start()) + 1
                symbol = match.group("sym")
                # A declaration whose symbol is defined in the same file is not a manual extern.
                if definitions_by_path.get(rel) and symbol in definitions_by_path[rel].get("symbols", []):
                    continue
                violations.append(
                    Violation(
                        "manual-extern-declaration",
                        rel,
                        line_no,
                        context_name,
                        symbol,
                        detail="manual extern declaration bypasses the approved runtime header",
                    )
                )

    # CMake direct compilation checks.
    if "ownership" in enabled:
        direct_allow = ownership.get("direct_compile_allowlist", {})
        for path, rel in cmake_paths:
            context_name, _ = policy.context_for(rel)
            try:
                text = path.read_text(encoding="utf-8", errors="ignore")
            except OSError:
                continue
            for line_no, line in enumerate(text.splitlines(), start=1):
                norm_line = normalize_path(line)
                if re.search(r"lib/base/string\.c(?![A-Za-z0-9_])", norm_line):
                    if context_name != "kernel":
                        violations.append(
                            Violation(
                                "kernel-private-string-source-compiled",
                                rel,
                                line_no,
                                context_name,
                                "lib/base/string.c",
                                detail="kernel-private string source is compiled into another target",
                            )
                        )
                for source_key, allowed_contexts in direct_allow.items():
                    key = normalize_path(source_key)
                    short = key.replace("core/", "")
                    if key in norm_line or short in norm_line:
                        if context_name not in allowed_contexts:
                            violations.append(
                                Violation(
                                    "shared-string-source-compiled",
                                    rel,
                                    line_no,
                                    context_name,
                                    key,
                                    detail="shared string implementation is compiled into an unauthorized target",
                                )
                            )

    violations.sort(key=lambda v: (v.file, v.line, v.rule, v.include, v.detail))
    return violations, files_scanned, [rel for _, rel in code_paths]


def _parse_compile_args(args: list[str]) -> tuple[list[str], list[str], list[str]]:
    includes: list[str] = []
    iquote: list[str] = []
    system: list[str] = []
    i = 0
    while i < len(args):
        arg = args[i]
        if arg == "-I" and i + 1 < len(args):
            includes.append(args[i + 1])
            i += 2
            continue
        if arg.startswith("-I") and len(arg) > 2:
            includes.append(arg[2:])
            i += 1
            continue
        if arg == "-iquote" and i + 1 < len(args):
            iquote.append(args[i + 1])
            i += 2
            continue
        if arg.startswith("-iquote") and len(arg) > 7:
            iquote.append(arg[7:])
            i += 1
            continue
        if arg in ("-isystem", "-idirafter") and i + 1 < len(args):
            system.append(args[i + 1])
            i += 2
            continue
        if arg.startswith("-isystem") and len(arg) > 8:
            system.append(arg[8:])
            i += 1
            continue
        i += 1
    return includes, iquote, system


def _resolve_include_from_metadata(
    repo_root: Path,
    source_rel: str,
    include: str,
    quoted: bool,
    include_dirs: list[str],
    iquote_dirs: list[str],
    system_dirs: list[str],
    host_system_fallback: bool = True,
) -> tuple[str | None, str | None, bool]:
    """Resolve an include using metadata include ordering.

    Returns (repo-relative path or None, absolute candidate, used_host_fallback).
    """
    search_dirs: list[str] = []
    if quoted:
        source_abs = repo_root / source_rel
        search_dirs.append(str(source_abs.parent))
    search_dirs.extend(iquote_dirs)
    search_dirs.extend(include_dirs)
    search_dirs.extend(system_dirs)

    header = normalize_path(include)
    for directory in search_dirs:
        candidate = Path(directory) / header
        try:
            exists = candidate.is_file()
        except OSError:
            exists = False
        if exists:
            rel, absolute = resolve_within_repo(repo_root, str(candidate))
            return rel, absolute, False

    if host_system_fallback:
        for sysdir in ("/usr/include", "/usr/local/include"):
            candidate = Path(sysdir) / header
            if candidate.is_file():
                return None, normalize_path(str(candidate)), True
        if header in HOSTED_HEADER_FALLBACKS:
            return None, f"/usr/include/{header}", True
    return None, None, False


def _classify_metadata_header(
    policy: PolicyView,
    repo_root: Path,
    *,
    source_rel: str,
    target: str,
    line: int,
    include: str,
    quoted: bool,
    resolved_rel: str | None,
    resolved_abs: str | None,
    host_fallback: bool,
    host_system_fallback: bool,
) -> Violation | None:
    context_name, ctx = policy.context_for(source_rel)
    if host_fallback or (resolved_abs and is_host_disk_path(resolved_abs) and resolved_rel is None):
        return _header_rule(
            policy,
            source_rel=source_rel,
            context_name=context_name,
            ctx=ctx,
            include=include,
            line=line,
            quoted=quoted,
            resolved_rel=None,
            resolved_abs=resolved_abs,
            host_resolution=True,
            target=target,
        )
    # Existing static header rules plus resolution-specific shadowing.
    violation = _header_rule(
        policy,
        source_rel=source_rel,
        context_name=context_name,
        ctx=ctx,
        include=include,
        line=line,
        quoted=quoted,
        resolved_rel=resolved_rel,
        resolved_abs=resolved_abs,
        target=target,
    )
    if violation:
        return violation
    if resolved_rel and posixpath.basename(include) in policy.approved_headers:
        expected = f"{policy.standard_root}/{normalize_path(include)}"
        if resolved_rel != expected and ctx.get("allow_standard_headers", False):
            return Violation(
                "header-shadowing",
                source_rel,
                line,
                context_name,
                normalize_path(include),
                detail=f"resolved header '{resolved_rel}' shadows approved header '{expected}'",
                resolved=resolved_rel,
                target=target,
            )
    if resolved_rel and ctx.get("freestanding", False):
        if resolved_rel.startswith("quality/") or resolved_rel.startswith("tools/"):
            return Violation(
                "test-header-include",
                source_rel,
                line,
                context_name,
                normalize_path(include),
                detail="freestanding target resolves header from hosted test or tool directory",
                resolved=resolved_rel,
                target=target,
            )
    return None


def load_compile_commands(path: Path) -> list[dict]:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, json.JSONDecodeError) as exc:
        raise MetadataError(f"Cannot read compile_commands '{path}': {exc}") from exc
    if not isinstance(data, list):
        raise MetadataError(f"Malformed compile_commands '{path}': expected a JSON array")
    entries = []
    for index, entry in enumerate(data):
        if not isinstance(entry, dict):
            raise MetadataError(f"Malformed compile_commands entry {index}: expected object")
        file_value = entry.get("file")
        directory = entry.get("directory", ".")
        if not isinstance(file_value, str) or not file_value or not isinstance(directory, str):
            raise MetadataError(f"Malformed compile_commands entry {index}: missing file or directory")
        args = entry.get("arguments")
        if args is None:
            command = entry.get("command")
            if not isinstance(command, str):
                raise MetadataError(f"Malformed compile_commands entry {index}: missing command")
            import shlex
            args = shlex.split(command, posix=(os.name != "nt"))
        if not isinstance(args, list) or not all(isinstance(a, str) for a in args):
            raise MetadataError(f"Malformed compile_commands entry {index}: invalid arguments")
        entries.append({
            "file": file_value,
            "directory": directory,
            "args": args,
            "output": entry.get("output", ""),
        })
    return entries


def audit_compile_commands(policy: PolicyView, repo_root: Path, path: Path) -> tuple[list[Violation], int]:
    entries = load_compile_commands(path)
    violations: list[Violation] = []
    for entry in entries:
        file_path = entry["file"]
        if not os.path.isabs(file_path):
            file_path = os.path.join(entry["directory"], file_path)
        source_rel, source_abs = resolve_within_repo(repo_root, file_path)
        if source_rel is None:
            continue
        source_file = repo_root / source_rel
        try:
            text = source_file.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        includes_dirs, iquote_dirs, system_dirs = _parse_compile_args(entry["args"])
        abs_dirs = []
        for values in (includes_dirs, iquote_dirs, system_dirs):
            converted = []
            for value in values:
                if os.path.isabs(value):
                    converted.append(value)
                else:
                    converted.append(os.path.normpath(os.path.join(entry["directory"], value)))
            abs_dirs.append(converted)
        include_dirs, iquote_dirs, system_dirs = abs_dirs
        host_fallback = "-nostdinc" not in entry["args"]
        target = posixpath.basename(normalize_path(entry["output"] or source_rel))
        for line_no, include, quoted, _ in parse_includes(text, source_rel):
            resolved_rel, resolved_abs, used_host = _resolve_include_from_metadata(
                repo_root, source_rel, include, quoted,
                include_dirs, iquote_dirs, system_dirs, host_fallback,
            )
            violation = _classify_metadata_header(
                policy, repo_root,
                source_rel=source_rel,
                target=target,
                line=line_no,
                include=include,
                quoted=quoted,
                resolved_rel=resolved_rel,
                resolved_abs=resolved_abs,
                host_fallback=used_host,
                host_system_fallback=host_fallback,
            )
            if violation:
                violations.append(violation)
    return violations, len(entries)


def parse_depfile(text: str) -> list[tuple[str, list[str]]]:
    text = text.replace("\\\r\n", " ").replace("\\\n", " ")
    rules: list[tuple[str, list[str]]] = []
    for raw_line in text.splitlines():
        if ":" not in raw_line:
            continue
        target, deps_text = raw_line.split(":", 1)
        deps: list[str] = []
        current = ""
        i = 0
        while i < len(deps_text):
            ch = deps_text[i]
            if ch == "\\" and i + 1 < len(deps_text):
                current += deps_text[i + 1]
                i += 2
                continue
            if ch.isspace():
                if current:
                    deps.append(current)
                    current = ""
                i += 1
                continue
            current += ch
            i += 1
        if current:
            deps.append(current)
        rules.append((normalize_path(target), [normalize_path(d) for d in deps]))
    return rules


def _audit_dependency_paths(
    policy: PolicyView,
    repo_root: Path,
    *,
    source_rel: str | None,
    target: str,
    header_paths: list[str],
    base_dir: Path,
    line: int = 1,
) -> list[Violation]:
    violations: list[Violation] = []
    if source_rel is None:
        context_name, ctx = "unclassified", {
            "name": "unclassified",
            "allow_standard_headers": False,
            "allow_hosted_only_headers": False,
            "allow_kernel_private_includes": False,
        }
    else:
        context_name, ctx = policy.context_for(source_rel)
    for dep in header_paths:
        header_base = posixpath.basename(dep)
        if header_base in policy.compiler_headers:
            continue
        resolved_rel: str | None = None
        resolved_abs: str | None = None
        host = False
        if os.path.isabs(dep) or re.match(r"^[a-z]:/", dep):
            resolved_rel, resolved_abs = resolve_within_repo(repo_root, dep)
            if resolved_rel is None:
                host = True
        else:
            candidate = base_dir / dep
            resolved_rel, resolved_abs = resolve_within_repo(repo_root, str(candidate))
            if resolved_rel is None and is_host_disk_path(dep):
                host = True
        rule_file = source_rel or target
        violation = _header_rule(
            policy,
            source_rel=rule_file,
            context_name=context_name,
            ctx=ctx,
            include=header_base if (host or resolved_rel) else dep,
            line=line,
            quoted=False,
            resolved_rel=resolved_rel,
            resolved_abs=resolved_abs,
            host_resolution=host,
            target=target,
        )
        if violation:
            violations.append(violation)
    return violations


def audit_depfile(policy: PolicyView, repo_root: Path, path: Path) -> tuple[list[Violation], int]:
    try:
        text = path.read_text(encoding="utf-8", errors="ignore")
    except OSError as exc:
        raise MetadataError(f"Cannot read depfile '{path}': {exc}") from exc
    rules = parse_depfile(text)
    violations: list[Violation] = []
    for target, deps in rules:
        source_rel = None
        for dep in deps:
            if dep.endswith((".c", ".cc", ".cpp")):
                rel, _ = resolve_within_repo(repo_root, dep if os.path.isabs(dep) else str(path.parent / dep))
                if rel:
                    source_rel = rel
                    break
        if source_rel is None:
            rel, _ = resolve_within_repo(repo_root, target if os.path.isabs(target) else str(path.parent / target))
            source_rel = rel
        violations.extend(
            _audit_dependency_paths(
                policy, repo_root,
                source_rel=source_rel,
                target=target,
                header_paths=deps,
                base_dir=path.parent,
            )
        )
    return violations, len(rules)


def parse_include_trace(text: str) -> list[str]:
    paths: list[str] = []
    for line in text.splitlines():
        match = re.match(r"^\.+\s+(.+)$", line.rstrip("\r"))
        if match:
            paths.append(normalize_path(match.group(1).strip()))
    return paths


def audit_include_trace(
    policy: PolicyView,
    repo_root: Path,
    trace_path: Path,
    source_rel: str | None,
    base_dir: Path | None = None,
) -> tuple[list[Violation], int]:
    try:
        text = trace_path.read_text(encoding="utf-8", errors="ignore")
    except OSError as exc:
        raise MetadataError(f"Cannot read include trace '{trace_path}': {exc}") from exc
    paths = parse_include_trace(text)
    violations = _audit_dependency_paths(
        policy, repo_root,
        source_rel=source_rel,
        target=normalize_path(source_rel or trace_path.name),
        header_paths=paths,
        base_dir=base_dir or repo_root,
    )
    return violations, len(paths)


def _load_cmake_api_entries(repo_root: Path, reply_dir: Path) -> list[dict]:
    indexes = list(reply_dir.glob("index-*.json"))
    if not indexes:
        raise MetadataError(f"No CMake File API reply index in '{reply_dir}'")
    index_path = max(indexes, key=lambda p: (p.stat().st_mtime_ns, p.name))
    try:
        index_data = json.loads(index_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise MetadataError(f"Cannot read CMake File API index '{index_path}': {exc}") from exc
    responses = []
    reply = index_data.get("reply", {}) if isinstance(index_data, dict) else {}
    if isinstance(reply, dict):
        for client in reply.values():
            if not isinstance(client, dict):
                continue
            for query in client.values():
                if isinstance(query, dict) and isinstance(query.get("responses"), list):
                    responses.extend(query["responses"])
    codemodel_responses = [r for r in responses if isinstance(r, dict) and r.get("kind") == "codemodel"]
    if len(codemodel_responses) != 1:
        raise MetadataError(f"CMake File API index '{index_path}' has no unique codemodel response")
    codemodel_file = codemodel_responses[0].get("jsonFile")
    if not isinstance(codemodel_file, str):
        raise MetadataError("CMake File API codemodel response has no jsonFile")
    codemodel_path = (reply_dir / codemodel_file).resolve()
    try:
        codemodel = json.loads(codemodel_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise MetadataError(f"Cannot read CMake codemodel '{codemodel_path}': {exc}") from exc

    entries: list[dict] = []
    configurations = codemodel.get("configurations", []) if isinstance(codemodel, dict) else []
    for configuration in configurations:
        for target_ref in configuration.get("targets", []):
            target_file = target_ref.get("jsonFile")
            if not isinstance(target_file, str):
                continue
            target_path = (reply_dir / target_file).resolve()
            try:
                target = json.loads(target_path.read_text(encoding="utf-8"))
            except (OSError, json.JSONDecodeError) as exc:
                raise MetadataError(f"Cannot read CMake target '{target_path}': {exc}") from exc
            sources = target.get("sources", [])
            for group in target.get("compileGroups", []):
                includes = [
                    item.get("path", "") for item in group.get("includes", [])
                    if isinstance(item, dict) and item.get("path")
                ]
                args = ["-I" + include for include in includes]
                for source_index in group.get("sourceIndexes", []):
                    if not isinstance(source_index, int) or source_index >= len(sources):
                        continue
                    source = sources[source_index].get("path")
                    if not isinstance(source, str):
                        continue
                    entries.append({
                        "file": source,
                        "directory": str(repo_root),
                        "args": args,
                        "output": target.get("name", ""),
                    })
    return entries


def audit_cmake_file_api(policy: PolicyView, repo_root: Path, reply_dir: Path) -> tuple[list[Violation], int]:
    entries = _load_cmake_api_entries(repo_root, reply_dir)
    violations: list[Violation] = []
    for entry in entries:
        source_rel, _ = resolve_within_repo(repo_root, entry["file"])
        if source_rel is None:
            continue
        try:
            text = (repo_root / source_rel).read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        include_dirs, iquote_dirs, system_dirs = _parse_compile_args(entry["args"])
        target = entry["output"] or posixpath.basename(source_rel)
        for line_no, include, quoted, _ in parse_includes(text, source_rel):
            resolved_rel, resolved_abs, used_host = _resolve_include_from_metadata(
                repo_root, source_rel, include, quoted,
                include_dirs, iquote_dirs, system_dirs, True,
            )
            violation = _classify_metadata_header(
                policy, repo_root,
                source_rel=source_rel,
                target=target,
                line=line_no,
                include=include,
                quoted=quoted,
                resolved_rel=resolved_rel,
                resolved_abs=resolved_abs,
                host_fallback=used_host,
                host_system_fallback=True,
            )
            if violation:
                violations.append(violation)
    return violations, len(entries)


def parse_baseline(path: Path) -> tuple[list[tuple[int, str]], list[str]]:
    """Return (entries as (line_no, key), format errors)."""
    if not path.exists():
        return [], []
    entries: list[tuple[int, str]] = []
    errors: list[str] = []
    seen: dict[str, int] = {}
    for line_no, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), start=1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        fields = line.split("|")
        if len(fields) != BASELINE_FIELDS:
            errors.append(f"{path.name}:{line_no}: expected {BASELINE_FIELDS} fields, got {len(fields)}")
            continue
        rule, file_value, line_value, _context, include = fields
        if rule not in KNOWN_RULES:
            errors.append(f"{path.name}:{line_no}: unknown baseline rule '{rule}'")
            continue
        if not line_value.isdigit() or int(line_value) <= 0:
            errors.append(f"{path.name}:{line_no}: invalid line number '{line_value}'")
            continue
        normalized_file = normalize_path(file_value)
        if normalized_file.startswith("/") or ".." in normalized_file.split("/"):
            errors.append(f"{path.name}:{line_no}: baseline file path must be repository-relative")
            continue
        if not include:
            errors.append(f"{path.name}:{line_no}: empty baseline detail field")
            continue
        key = "|".join((rule, normalized_file, line_value, _context, include))
        if key in seen:
            errors.append(f"{path.name}:{line_no}: duplicate baseline entry (first at line {seen[key]})")
            continue
        seen[key] = line_no
        entries.append((line_no, key))
    return entries, errors


def validate_baseline_entries(
    baseline_entries: list[tuple[int, str]],
    violations: list[Violation],
    *,
    allow_stale: bool = False,
) -> tuple[set[str], list[Violation], list[str]]:
    keys = {v.baseline_key() for v in violations}
    matched: set[str] = set()
    stale: list[Violation] = []
    for line_no, key in baseline_entries:
        if key in keys:
            matched.add(key)
        elif not allow_stale:
            rule, file_value, line_value, context_name, include = key.split("|")
            stale.append(
                Violation(
                    "stale-baseline-entry",
                    file_value,
                    int(line_value),
                    context_name,
                    include,
                    detail=f"baseline entry at line {line_no} no longer matches a current finding",
                )
            )
    return matched, stale, []


def format_baseline(violations: list[Violation]) -> str:
    lines = [
        "# Baseline keys for tools/lint/check_freestanding_deps.py",
        "# Format: rule|file|line|context|include",
        "# Entries are pre-existing findings only. Remove an entry when its finding is fixed.",
    ]
    for key in sorted({v.baseline_key() for v in violations}):
        lines.append(key)
    return "\n".join(lines) + "\n"


def build_report(
    *,
    violations: list[Violation],
    new_violations: list[Violation],
    stale: list[Violation],
    baseline_errors: list[str],
    files_scanned: int,
    baseline_used: str | None,
    baseline_count: int,
    changed_files: list[str] | None,
    metadata_status: str,
    metadata_reasons: list[str],
    strict: bool,
    status: str,
) -> dict:
    return {
        "tool": TOOL_NAME,
        "schema_version": SCHEMA_VERSION,
        "policy_id": "BH-BUILD-P0-009",
        "strict": strict,
        "status": status,
        "files_scanned": files_scanned,
        "total_findings": len(violations),
        "new_findings": len(new_violations),
        "baseline_used": baseline_used,
        "baseline_entries": baseline_count,
        "stale_baseline_entries": [v.as_dict() for v in stale],
        "malformed_baseline_entries": baseline_errors,
        "changed_files_filter": changed_files or [],
        "metadata": {"status": metadata_status, "reasons": metadata_reasons},
        "findings": [v.as_dict() for v in new_violations],
        "all_current_findings": [v.as_dict() for v in violations],
    }


def _format_text(report: dict) -> str:
    lines = [
        "Freestanding Dependency and Runtime Ownership Check (BH-BUILD-P0-009)",
        f"Status: {report['status']}",
        f"Files scanned: {report['files_scanned']}",
        f"Total current findings: {report['total_findings']}",
        f"New findings: {report['new_findings']}",
        f"Baseline entries applied: {report['baseline_entries']}",
        f"Metadata: {report['metadata']['status']}",
    ]
    for reason in report["metadata"]["reasons"]:
        lines.append(f"  metadata note: {reason}")
    for error in report["malformed_baseline_entries"]:
        lines.append(f"[VIOLATION] malformed-baseline-entry: {error}")
    if report["findings"]:
        lines.append("")
        lines.append("--- New findings ---")
        for item in report["findings"]:
            evidence = f" resolved={item['resolved']}" if item["resolved"] else ""
            target = f" target={item['target']}" if item["target"] else ""
            lines.append(
                f"{item['file']}:{item['line']}: [{item['rule']}] context={item['context']} "
                f"include={item['include']}{evidence}{target} :: {item['detail']}"
            )
    elif not report["malformed_baseline_entries"]:
        lines.append("No new freestanding dependency violations detected.")
    if report["stale_baseline_entries"]:
        lines.append("")
        lines.append("--- Stale baseline entries ---")
        for item in report["stale_baseline_entries"]:
            lines.append(
                f"{item['file']}:{item['line']}: [stale-baseline-entry] {item['detail']}"
            )
    return "\n".join(lines) + "\n"


def run_check(
    repo_root: Path,
    policy_path: Path,
    *,
    baseline_path: Path | None = None,
    no_baseline: bool = False,
    strict: bool = False,
    allow_stale_baseline: bool = False,
    fail_on_stale_baseline: bool = False,
    changed_files: list[str] | None = None,
    compile_commands: list[Path] | None = None,
    depfiles: list[Path] | None = None,
    include_traces: list[Path] | None = None,
    trace_source: str | None = None,
    trace_base_dir: Path | None = None,
    cmake_file_api: list[Path] | None = None,
    require_metadata: bool = False,
    enabled_checks: set[str] | None = None,
) -> tuple[dict, int, list[Violation]]:
    policy = PolicyView(load_policy(policy_path))
    enabled = enabled_checks or {"headers", "ownership"}
    result = ScanResult()
    violations, scanned, _ = _scan_tree(repo_root, policy, enabled)
    result.violations.extend(violations)
    result.files_scanned = scanned

    reasons: list[str] = []
    metadata_requested = bool(compile_commands or depfiles or include_traces or cmake_file_api)
    metadata_available = False
    for path in compile_commands or []:
        try:
            found, _ = audit_compile_commands(policy, repo_root, path)
            result.violations.extend(found)
            metadata_available = True
        except MetadataError as exc:
            reasons.append(str(exc))
    for path in depfiles or []:
        try:
            found, _ = audit_depfile(policy, repo_root, path)
            result.violations.extend(found)
            metadata_available = True
        except MetadataError as exc:
            reasons.append(str(exc))
    for path in include_traces or []:
        try:
            source_rel = normalize_path(trace_source) if trace_source else None
            found, _ = audit_include_trace(policy, repo_root, path, source_rel, trace_base_dir)
            result.violations.extend(found)
            metadata_available = True
        except MetadataError as exc:
            reasons.append(str(exc))
    for reply_dir in cmake_file_api or []:
        try:
            found, _ = audit_cmake_file_api(policy, repo_root, reply_dir)
            result.violations.extend(found)
            metadata_available = True
        except MetadataError as exc:
            reasons.append(str(exc))

    if metadata_requested and not metadata_available:
        result.metadata_status = "BLOCKED"
    elif metadata_available:
        result.metadata_status = "PASS" if not reasons else "PARTIAL"
    else:
        result.metadata_status = "NOT_RUN"
        reasons.append("no compiler metadata supplied; transitive resolution checks were not run")
    result.metadata_reasons = reasons
    result.violations.sort(key=lambda v: (v.file, v.line, v.rule, v.include, v.detail))

    baseline_entries: list[tuple[int, str]] = []
    baseline_errors: list[str] = []
    baseline_label: str | None = None
    if baseline_path is not None and not no_baseline:
        baseline_label = str(baseline_path)
        baseline_entries, baseline_errors = parse_baseline(baseline_path)

    current_keys = {v.baseline_key() for v in result.violations}
    baseline_keys = {key for _, key in baseline_entries}
    stale: list[Violation] = []
    for line_no, key in baseline_entries:
        if key not in current_keys and not allow_stale_baseline:
            rule, file_value, line_value, context_name, include = key.split("|")
            stale.append(
                Violation(
                    "stale-baseline-entry",
                    file_value,
                    int(line_value),
                    context_name,
                    include,
                    detail=f"baseline entry at line {line_no} no longer matches a current finding",
                )
            )

    new_violations = [v for v in result.violations if v.baseline_key() not in baseline_keys]
    changed_set: set[str] | None = None
    if changed_files:
        changed_set = {normalize_path(Path(item).as_posix()) for item in changed_files}
        new_violations = [v for v in new_violations if normalize_path(v.file) in changed_set]

    blocked = require_metadata and metadata_requested and not metadata_available
    if blocked:
        status = "BLOCKED"
        exit_code = EXIT_BLOCKED
    elif new_violations or baseline_errors:
        status = "FAIL"
        exit_code = EXIT_VIOLATIONS
    elif fail_on_stale_baseline and stale:
        status = "FAIL"
        exit_code = EXIT_VIOLATIONS
    else:
        status = "PASS"
        exit_code = EXIT_OK

    report = build_report(
        violations=result.violations,
        new_violations=new_violations,
        stale=stale,
        baseline_errors=baseline_errors,
        files_scanned=result.files_scanned,
        baseline_used=baseline_label,
        baseline_count=len(baseline_entries),
        changed_files=changed_files,
        metadata_status=result.metadata_status,
        metadata_reasons=result.metadata_reasons,
        strict=strict,
        status=status,
    )
    return report, exit_code, result.violations


def build_parser() -> argparse.ArgumentParser:
    default_root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=default_root)
    parser.add_argument("--policy", type=Path, default=None)
    parser.add_argument("--baseline", type=Path, default=None)
    parser.add_argument("--no-baseline", action="store_true")
    parser.add_argument("--write-baseline", type=Path, default=None)
    parser.add_argument("--strict", action="store_true")
    parser.add_argument("--allow-stale-baseline", action="store_true")
    parser.add_argument(
        "--fail-on-stale-baseline",
        action="store_true",
        help="Fail when a baseline entry no longer matches a current finding",
    )
    parser.add_argument("--changed-files", nargs="*", default=None)
    parser.add_argument("--compile-commands", action="append", type=Path, default=[])
    parser.add_argument("--depfile", action="append", type=Path, default=[])
    parser.add_argument("--include-trace", action="append", type=Path, default=[])
    parser.add_argument("--trace-source", default=None)
    parser.add_argument("--trace-base-dir", type=Path, default=None)
    parser.add_argument("--cmake-file-api", action="append", type=Path, default=[])
    parser.add_argument("--require-metadata", action="store_true")
    parser.add_argument("--format", choices=["text", "json"], default="text")
    parser.add_argument("--json", action="store_true", help="Alias for --format json")
    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    repo_root = args.root.resolve()
    policy_path = (args.policy or (repo_root / DEFAULT_POLICY)).resolve()
    if not policy_path.exists():
        policy_path = (Path(__file__).resolve().parents[2] / DEFAULT_POLICY).resolve()
    baseline_path = args.baseline
    if baseline_path is None and not args.no_baseline:
        baseline_path = (repo_root / DEFAULT_BASELINE).resolve()

    try:
        report, exit_code, violations = run_check(
            repo_root,
            policy_path,
            baseline_path=baseline_path,
            no_baseline=args.no_baseline,
            strict=args.strict,
            allow_stale_baseline=args.allow_stale_baseline,
            fail_on_stale_baseline=args.fail_on_stale_baseline,
            changed_files=args.changed_files,
            compile_commands=args.compile_commands,
            depfiles=args.depfile,
            include_traces=args.include_trace,
            trace_source=args.trace_source,
            trace_base_dir=args.trace_base_dir,
            cmake_file_api=args.cmake_file_api,
            require_metadata=args.require_metadata,
        )
    except PolicyError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return EXIT_BLOCKED

    if args.write_baseline:
        destination = args.write_baseline if args.write_baseline.is_absolute() else repo_root / args.write_baseline
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_text(format_baseline(violations), encoding="utf-8")
        print(f"Baseline written to: {destination}")

    if args.format == "json" or args.json:
        print(json.dumps(report, indent=2, sort_keys=True, ensure_ascii=True))
    else:
        sys.stdout.write(_format_text(report))
    return exit_code


if __name__ == "__main__":
    sys.exit(main())
