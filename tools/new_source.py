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
"""Create a new source file pair with the licence header, layer namespace and a doc stub.

The Author line is your git user.name (or --author). The Copyright line names the project owner.

Usage:
  tools/new_source.py DSP/Effects/Filter/FilterEffect           # .h + .cpp
  tools/new_source.py Core/Units --header-only                  # .h only
  tools/new_source.py IO/ProjectSerialiser --test               # also Tests/IO/ProjectSerialiserTests.cpp

The first path component is the layer (Core, Model, DSP, IO, AI, Engine, UI, App). Re-run CMake's
configure step (or just build) afterwards: sources are globbed.
"""

import argparse
import datetime
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
NAMESPACES = {"Core": "core", "Model": "model", "DSP": "dsp", "IO": "io", "AI": "ai", "Engine": "engine", "UI": "ui", "App": "app"}

HEADER = """/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) {year} James Gibbons
 *
 * Author:   {author}
 * Created:  {date}
 * Modified: {date}
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
"""


def git_user_name():
    try:
        result = subprocess.run(["git", "-C", str(ROOT), "config", "user.name"], capture_output=True, text=True)
        return result.stdout.strip() if result.returncode == 0 else ""
    except OSError:
        return ""


def write(path, text):
    if path.exists():
        sys.exit(f"{path.relative_to(ROOT)} already exists")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")
    print(f"created {path.relative_to(ROOT)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("path", help="Layer/Sub/ClassName, without extension")
    parser.add_argument("--header-only", action="store_true", help="only create the .h")
    parser.add_argument("--test", action="store_true", help="also create a unit test file")
    parser.add_argument("--author", help="author name (default: git config user.name)")
    args = parser.parse_args()

    author = args.author or git_user_name()
    if not author:
        sys.exit("no author: pass --author \"Your Name\" or set git config user.name")

    rel = pathlib.PurePosixPath(args.path)
    layer, name = rel.parts[0], rel.name
    if layer not in NAMESPACES or len(rel.parts) < 2:
        sys.exit(f"path must start with a layer: {', '.join(NAMESPACES)}")

    today = datetime.date.today()
    header = HEADER.format(year=today.year, date=today.isoformat(), author=author)
    ns = f"gedit::{NAMESPACES[layer]}"
    base = ROOT / "Source" / rel

    write(base.with_suffix(".h"), f"""{header}
#pragma once

#include <juce_core/juce_core.h>

namespace {ns}
{{

/** TODO: describe what {name} is for, who owns it and which thread may call it. */
class {name}
{{
public:
    {name}() = default;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR({name})
}};

}} // namespace {ns}
""")

    if not args.header_only:
        write(base.with_suffix(".cpp"), f"""{header}
#include "{rel.with_suffix('.h')}"

namespace {ns}
{{

}} // namespace {ns}
""")

    if args.test:
        write(ROOT / "Tests" / layer / f"{name}Tests.cpp", f"""{header}
#include "{rel.with_suffix('.h')}"

namespace {ns}
{{

class {name}Tests : public juce::UnitTest
{{
public:
    {name}Tests() : juce::UnitTest("{name}", "GEdit") {{}}

    void runTest() override
    {{
        beginTest("TODO");
        expect(true);
    }}
}};

static {name}Tests {name[0].lower() + name[1:]}Tests;

}} // namespace {ns}
""")


if __name__ == "__main__":
    main()
