#!/usr/bin/env python3
"""
run_quality_checks.py - Lightweight project audit.

Checks repository invariants: required files, JSON validity, evidence packet
lifecycle fields, evidence index links, dependency index regeneration, and the
prioritizer queue. Target-agnostic; evidence subsystems are discovered, not hardcoded.

Use:
  python tools/run_quality_checks.py --root .
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
import urllib.parse
from dataclasses import dataclass
from pathlib import Path
from typing import Any


DONE_STATES = {"DONE", "SHADOW_PASS", "SUPERSEDED", "SHADOW_RUN_VERIFIED", "AVAILABLE"}
VALID_STATUSES = DONE_STATES | {
    "UNKNOWN",
    "IDENTIFIED",
    "DECOMPILED",
    "EVIDENCE_READY",
    "IMPLEMENTED",
    "COMPILED",
    "SHADOW_READY",
}


@dataclass
class Finding:
    level: str
    message: str
    path: str = ""


def add(findings: list[Finding], level: str, message: str, path: Path | str = "") -> None:
    findings.append(Finding(level, message, str(path)))


def rel(path: Path, root: Path) -> str:
    try:
        return str(path.relative_to(root))
    except ValueError:
        return str(path)


def read_text(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def run_python(root: Path, args: list[str]) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, *args],
        cwd=root,
        text=True,
        capture_output=True,
        check=False,
    )


def load_json(path: Path, findings: list[Finding], root: Path) -> Any | None:
    try:
        return json.loads(read_text(path))
    except FileNotFoundError:
        add(findings, "ERROR", "missing JSON file", rel(path, root))
    except json.JSONDecodeError as exc:
        add(findings, "ERROR", f"invalid JSON: {exc}", rel(path, root))
    return None


def evidence_packets(root: Path) -> list[Path]:
    """All per-function evidence packets: docs/evidence/<subsystem>/<fn>.md.

    Subsystems are discovered (any directory under docs/evidence except _audit); files
    starting with '_' (batch logs, maps, the index) are not packets."""
    evidence_root = root / "docs" / "evidence"
    packets: list[Path] = []
    if not evidence_root.exists():
        return packets
    for path in evidence_root.rglob("*.md"):
        parts = set(path.parts)
        if "_audit" in parts:
            continue
        try:
            rel_parts = path.relative_to(evidence_root).parts
            owner = rel_parts[0]
        except (IndexError, ValueError):
            continue
        if len(rel_parts) == 1:
            # A file sitting directly in docs/evidence/ is not a per-function packet -- it is the
            # index or a readme. Only '_'-prefixed ones were skipped before, so README.md was being
            # held to the packet template and failing it 4 times over.
            continue
        if owner.startswith("_"):  # top-level files like _index.md
            continue
        if path.name.startswith("_"):
            continue
        packets.append(path)
    return sorted(packets)


def parse_field(content: str, field: str) -> str:
    m = re.search(rf"^{re.escape(field)}:\s*(.+)$", content, re.MULTILINE)
    return m.group(1).strip() if m else ""


def check_required(root: Path, findings: list[Finding]) -> None:
    required = [
        "CLAUDE.md",
        "docs/ai/claude-core.md",
        "docs/ai/workflow.md",
        "docs/evidence/_index.md",
        "docs/evidence/_audit/status.json",
        "tools/dep_index.py",
        "tools/prioritize.py",
        # tools/hook_codegen.py was REMOVED 2026-07-17 with shadow mode (a dead relic copied from
        # another project, never used on this target). Requiring it made this check fail forever.
        "tools/match_function_2.py",
        "tools/verify_tu.py",
        "tools/audit_bytematch.py",
    ]
    for item in required:
        path = root / item
        if not path.exists():
            add(findings, "ERROR", "required path is missing", item)


def check_status(root: Path, findings: list[Finding]) -> None:
    path = root / "docs" / "evidence" / "_audit" / "status.json"
    status = load_json(path, findings, root)
    if not isinstance(status, dict):
        return
    if not status.get("project"):
        add(findings, "WARN", "status.json lacks a 'project' field", rel(path, root))
    counts = status.get("counts")
    if not isinstance(counts, dict):
        add(findings, "ERROR", "status.json counts object is missing", rel(path, root))
    blockers = status.get("blockers")
    if not isinstance(blockers, list):
        add(findings, "ERROR", "status.json blockers list is missing", rel(path, root))


def check_evidence(root: Path, findings: list[Finding]) -> None:
    for path in evidence_packets(root):
        content = read_text(path)
        rpath = rel(path, root)
        if "## Target" not in content:
            add(findings, "ERROR", "evidence packet lacks ## Target", rpath)
        if not parse_field(content, "Tier"):
            add(findings, "ERROR", "evidence packet lacks Tier", rpath)
        if "STATIC_IMPLEMENTATION_READY:" not in content:
            add(findings, "ERROR", "evidence packet lacks STATIC_IMPLEMENTATION_READY", rpath)
        else:
            sir = parse_field(content, "STATIC_IMPLEMENTATION_READY")
            if sir not in {"YES", "NO"}:
                add(findings, "ERROR", f"invalid STATIC_IMPLEMENTATION_READY value {sir!r}", rpath)
        status = parse_field(content, "Current status") or parse_field(content, "Status")
        status = status.split()[0] if status else ""
        if not status:
            add(findings, "ERROR", "evidence packet lacks lifecycle status", rpath)
        elif status not in VALID_STATUSES:
            add(findings, "WARN", f"unrecognized lifecycle status {status!r}", rpath)


def check_index_links(root: Path, findings: list[Finding]) -> None:
    index_path = root / "docs" / "evidence" / "_index.md"
    if not index_path.exists():
        return
    content = read_text(index_path)
    base = index_path.parent
    for link in re.findall(r"\]\(([^)]+\.md)\)", content):
        if link.startswith(("http://", "https://")):
            continue
        # Evidence dirs are named after OG .cpp files, which contain spaces ("File Support.cpp"),
        # so the index encodes them as %20. Resolve the percent-encoding before hitting the fs,
        # otherwise every link into a space-named directory reads as broken.
        link = urllib.parse.unquote(link)
        target = (base / link).resolve()
        if not target.exists():
            add(findings, "ERROR", f"broken evidence index link: {link}", rel(index_path, root))


def check_source_refs(root: Path, findings: list[Finding]) -> None:
    pattern = re.compile(r"^(Source file|Header file):\s+`<project>/([^`]+)`", re.MULTILINE)
    for path in evidence_packets(root):
        content = read_text(path)
        for _, project_rel in pattern.findall(content):
            target = root / project_rel
            if not target.exists():
                add(findings, "ERROR", f"referenced project file is missing: {project_rel}", rel(path, root))


def check_prioritizer_retired(root: Path, findings: list[Finding]) -> str:
    """2026-10-19: tools/dep_index.py and tools/prioritize.py are RETIRED (see
    docs/evidence/_audit/prioritizer-retire-2026-10-19.md). They must REFUSE to run.

    This replaces the old regenerate_dep_index/check_dep_index/check_prioritize calls, which
    would have turned a correct refusal into a false ERROR finding. It is a two-way gate:
      * a bare invocation must exit 3 (refusing). If someone un-retires the tool, that is an
        ERROR here -- the retirement cannot silently rot back into a quoted work order.
      * `--selftest` (the guard's both-directions non-vacuity control) must exit 0.
    """
    output_lines = []
    for tool in ("tools/prioritize.py", "tools/dep_index.py"):
        result = run_python(root, [tool, "--root", "."])
        out = (result.stdout + result.stderr).strip()
        if result.returncode != 3:
            add(findings, "ERROR",
                f"{tool} is retired and must refuse with exit 3; it exited "
                f"{result.returncode} -- do NOT consume its output as a work order: "
                f"{out[:300]}", tool)
        else:
            add(findings, "WARN", f"{tool} is RETIRED and correctly refused to run "
                "(packet-derived dep index covers 1 of 261 packets); use status.json keyed "
                "by address plus coverage.json for dispatch", tool)
            output_lines.append(out)
    st = run_python(root, ["tools/prioritize.py", "--selftest"])
    st_out = (st.stdout + st.stderr).strip()
    if st.returncode != 0:
        add(findings, "ERROR", "retirement guard selftest failed (non-vacuity control is "
            "not holding): " + st_out[-400:], "tools/dep_index_guard.py")
    return "\n".join(output_lines)


def write_reports(root: Path, findings: list[Finding], prioritize_output: str) -> None:
    audit = root / "docs" / "evidence" / "_audit"
    audit.mkdir(parents=True, exist_ok=True)

    counts = {
        "ERROR": sum(1 for f in findings if f.level == "ERROR"),
        "WARN": sum(1 for f in findings if f.level == "WARN"),
    }
    payload = {
        "ok": counts["ERROR"] == 0,
        "counts": counts,
        "prioritize_output": prioritize_output,
        "findings": [f.__dict__ for f in findings],
    }
    (audit / "quality_checks.json").write_text(json.dumps(payload, indent=2), encoding="utf-8")

    lines = [
        "# Quality Checks",
        "",
        f"Result: {'PASS' if payload['ok'] else 'FAIL'}",
        f"Errors: {counts['ERROR']}",
        f"Warnings: {counts['WARN']}",
        "",
        "## Prioritizer",
        "",
        "```text",
        prioritize_output or "(no output)",
        "```",
        "",
        "## Findings",
        "",
    ]
    if findings:
        for finding in findings:
            path = f" ({finding.path})" if finding.path else ""
            lines.append(f"- {finding.level}: {finding.message}{path}")
    else:
        lines.append("- none")
    lines.append("")
    (audit / "quality_checks.md").write_text("\n".join(lines), encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description="Run lightweight project quality checks")
    parser.add_argument("--root", default=".", help="Project root")
    args = parser.parse_args()

    root = Path(args.root).resolve()
    findings: list[Finding] = []

    check_required(root, findings)
    check_status(root, findings)
    check_evidence(root, findings)
    check_index_links(root, findings)
    check_source_refs(root, findings)
    prioritize_output = check_prioritizer_retired(root, findings)

    write_reports(root, findings, prioritize_output)

    errors = sum(1 for f in findings if f.level == "ERROR")
    warnings = sum(1 for f in findings if f.level == "WARN")
    print(f"Quality checks {'PASS' if errors == 0 else 'FAIL'}: {errors} errors, {warnings} warnings")
    print("Wrote docs/evidence/_audit/quality_checks.json")
    print("Wrote docs/evidence/_audit/quality_checks.md")
    return 1 if errors else 0


if __name__ == "__main__":
    raise SystemExit(main())
