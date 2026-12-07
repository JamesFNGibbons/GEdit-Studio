#!/usr/bin/env python3
#
# GEdit Studio - an open-source editor for making DJ edits.
# Copyright (C) 2026 James Gibbons
#
# Author:   James Gibbons
# Created:  2026-12-07
# Modified: 2026-12-07
#
# This program is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
# even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License along with this program.
# If not, see <https://www.gnu.org/licenses/>.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Check that the source tree follows docs/CODING_STANDARDS.md.

Checks:
  * every source, CMake, script and config file starts with the GPL licence header, with at least
    one Author line and a valid Created / Modified date (Modified >= Created, neither in the future);
  * authors are only ever added: compared with the base revision (HEAD, or $GEDIT_STANDARDS_BASE,
    e.g. origin/main in CI), no Author line may disappear and Created may not change;
  * C++ headers use #pragma once;
  * #include "<Layer>/..." never reaches a higher layer;
  * every `namespace gedit::...` in a layer's files is inside that layer's namespace.

Usage: tools/check_sources.py [repo root]      (exit code 1 on any violation)
"""

import datetime
import os
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parent.parent)

# Folder under Source/ (and Tests/) -> (namespace, layers it may include). Order matters: low to high.
LAYERS = {
    "Core":   ("core",   []),
    "Model":  ("model",  ["Core"]),
    "DSP":    ("dsp",    ["Core"]),
    "IO":     ("io",     ["Core", "Model", "DSP"]),
    "AI":     ("ai",     ["Core", "Model", "DSP", "IO"]),
    "Engine": ("engine", ["Core", "Model", "DSP", "IO", "AI"]),
    "UI":     ("ui",     ["Core", "Model", "DSP", "IO", "AI", "Engine"]),
    "App":    ("app",    ["Core", "Model", "DSP", "IO", "AI", "Engine", "UI"]),
}

CPP_SUFFIXES = {".h", ".cpp"}
HASH_FILES = {"CMakeLists.txt", ".gitignore", ".gitattributes", ".clang-format", ".editorconfig"}
HASH_SUFFIXES = {".cmake", ".py"}
SKIP_DIRS = {".git", ".cache", ".claude", ".github", "docs"}

REQUIRED = [
    re.compile(r"GEdit Studio - an open-source editor for making DJ edits\.$"),
    re.compile(r"Copyright \(C\) \d{4}(-\d{4})? \S.*$"),
    re.compile(r"Author: +\S.*$"),
    re.compile(r"Created: +(\d{4}-\d{2}-\d{2})$"),
    re.compile(r"Modified: +(\d{4}-\d{2}-\d{2})$"),
    re.compile(r"GNU General Public License"),
    re.compile(r"SPDX-License-Identifier: GPL-3\.0-or-later$"),
]

errors = []


def error(path, line, message):
    errors.append(f"{path.relative_to(ROOT)}:{line}: {message}")


def header_lines(path, text):
    """The licence header's lines with comment markers stripped, or None if there is no header."""
    lines = text.splitlines()
    if path.suffix in CPP_SUFFIXES:
        if not lines or lines[0].strip() != "/*":
            return None
        block = []
        for line in lines[1:]:
            if line.strip() == "*/":
                return block
            block.append(re.sub(r"^\s*\*\s?", "", line))
        return None

    start = 1 if lines and lines[0].startswith("#!") else 0
    block = []
    for line in lines[start:]:
        if not line.startswith("#"):
            break
        block.append(re.sub(r"^#\s?", "", line))
    return block or None


AUTHOR = re.compile(r"Author: +(\S.*?)\s*$")
CREATED = re.compile(r"Created: +(\S+)\s*$")


def header_authors_and_created(path, text):
    block = header_lines(path, text) or []
    authors = [m.group(1) for m in (AUTHOR.search(l.strip()) for l in block) if m]
    created = next((m.group(1) for m in (CREATED.search(l.strip()) for l in block) if m), None)
    return authors, created


def base_revision_text(path):
    """The file's content at the base revision, or None if it didn't exist there / git is unavailable."""
    base = os.environ.get("GEDIT_STANDARDS_BASE", "HEAD")
    rel = path.relative_to(ROOT).as_posix()
    try:
        result = subprocess.run(["git", "-C", str(ROOT), "show", f"{base}:{rel}"], capture_output=True, text=True, encoding="utf-8")
    except OSError:
        return None
    return result.stdout if result.returncode == 0 else None


def check_authors_preserved(path, text):
    """Authors are append-only and Created never changes (docs/CODING_STANDARDS.md section 1)."""
    old_text = base_revision_text(path)
    if old_text is None:
        return
    old_authors, old_created = header_authors_and_created(path, old_text)
    new_authors, new_created = header_authors_and_created(path, text)

    for name in old_authors:
        if name not in new_authors:
            error(path, 1, f"Author '{name}' was removed; authors may only be added, never removed or replaced")
    if old_created and new_created and old_created != new_created:
        error(path, 1, f"Created date changed from {old_created} to {new_created}; it must never change")


def check_header(path, text):
    block = header_lines(path, text)
    if block is None:
        error(path, 1, "missing licence header (see docs/CODING_STANDARDS.md)")
        return

    check_authors_preserved(path, text)

    dates = {}
    for pattern in REQUIRED:
        match = next((pattern.search(l.strip()) for l in block if pattern.search(l.strip())), None)
        if match is None:
            error(path, 1, f"licence header is missing a line matching '{pattern.pattern}'")
        elif match.groups() and match.group(1):
            dates[pattern.pattern.split(":")[0]] = match.group(1)

    today = datetime.date.today()
    parsed = {}
    for key, value in dates.items():
        try:
            parsed[key] = datetime.date.fromisoformat(value)
        except ValueError:
            error(path, 1, f"{key} date '{value}' is not a valid YYYY-MM-DD date")
            continue
        if parsed[key] > today:
            error(path, 1, f"{key} date {value} is in the future")

    if "Created" in parsed and "Modified" in parsed and parsed["Modified"] < parsed["Created"]:
        error(path, 1, "Modified date is earlier than Created date")


def layer_of(path):
    parts = path.relative_to(ROOT).parts
    if len(parts) > 2 and parts[0] in ("Source", "Tests") and parts[1] in LAYERS:
        return parts[1]
    return None


def is_forward_declaration_block(lines, start):
    """True if the namespace block opening at lines[start] holds only `class X;` / `struct X;`."""
    body = " ".join(lines[start:start + 20])
    match = re.match(r"\s*namespace\s+[\w:]+\s*\{(.*?)\}", body)
    if not match:
        return False
    declarations = [d.strip() for d in match.group(1).split(";") if d.strip()]
    return bool(declarations) and all(re.fullmatch(r"(class|struct)\s+\w+", d) for d in declarations)


def check_cpp(path, text):
    code_lines = text.splitlines()

    if path.suffix == ".h" and not any(l.strip() == "#pragma once" for l in code_lines):
        error(path, 1, "header must use #pragma once")

    layer = layer_of(path)
    if layer is None:
        return

    namespace, allowed = LAYERS[layer]
    for number, line in enumerate(code_lines, 1):
        include = re.match(r'\s*#\s*include\s+"([A-Za-z]+)/', line)
        if include and include.group(1) in LAYERS:
            target = include.group(1)
            if target != layer and target not in allowed:
                error(path, number, f"layer {layer} must not include {target} (allowed: {', '.join(allowed) or 'none'})")

        ns = re.match(r"\s*namespace\s+gedit::([A-Za-z_:]+)", line)
        if ns and not (ns.group(1) == namespace or ns.group(1).startswith(namespace + "::")):
            # A block of forward declarations of a lower layer's types is fine.
            other = ns.group(1).split("::")[0]
            lower = {LAYERS[l][0] for l in allowed}
            if not (other in lower and is_forward_declaration_block(code_lines, number - 1)):
                error(path, number, f"files in {layer} must be in namespace gedit::{namespace}")


def files_to_check():
    for path in sorted(ROOT.rglob("*")):
        rel = path.relative_to(ROOT)
        if not path.is_file() or any(p in SKIP_DIRS or p.startswith("build") for p in rel.parts[:-1]):
            continue
        if path.suffix in CPP_SUFFIXES or path.suffix in HASH_SUFFIXES or path.name in HASH_FILES:
            yield path


def main():
    count = 0
    for path in files_to_check():
        text = path.read_text(encoding="utf-8")
        check_header(path, text)
        if path.suffix in CPP_SUFFIXES:
            check_cpp(path, text)
        count += 1

    if errors:
        print("\n".join(errors))
        print(f"\n{len(errors)} problem(s) in {count} files. See docs/CODING_STANDARDS.md.")
        return 1

    print(f"Source standards OK ({count} files).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
