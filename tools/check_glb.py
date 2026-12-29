#!/usr/bin/env python3
"""Fail when the official glTF checker finds something in a GLB file that our programs write.

Runs every program called city-grammar-*-glb in a folder of a build, with a file to write as its
only argument, and then Khronos' glTF-Validator over each file. A new program with such a name is
covered without a change here or in the workflow. .github/workflows/build.yml runs this on Linux and
says which release of the checker it takes. By hand, after a build, with the checker unpacked from
https://github.com/KhronosGroup/glTF-Validator/releases:

    python3 tools/check_glb.py out/build/linux/tests path/to/gltf_validator

The checker calls what it finds an error, a warning, an info or a hint. All four fail, because our
files are plain enough to need none of them. ACCEPTED holds the exceptions, each with its reason.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

PROGRAMS = "city-grammar-*-glb"

# What the checker may find without failing: its code, the beginning of the place in the file's JSON,
# and why that is all right for us. An error is never all right. The codes are in
# https://github.com/KhronosGroup/glTF-Validator/blob/main/ISSUES.md.
ACCEPTED: dict[tuple[str, str], str] = {
    # Only for materials: an unused mesh, accessor or part of the buffer is a mistake of the writer.
    ("UNUSED_OBJECT", "/materials/"): (
        "the test programs write a material for every colour of the library, used or not, so that "
        "a colour's index is also its material's"
    ),
}

# The checker's words for its severities, 0 to 3, and the name of each one's number in its report.
SEVERITIES = ["error", "warning", "info", "hint"]
COUNTS = ["numErrors", "numWarnings", "numInfos", "numHints"]

# A mistake in a mesh often comes back for each of its triangles.
SHOWN_PER_KIND = 5


def read_json_chunk(path: Path) -> dict:
    """The JSON of a GLB file, or nothing when the file is too broken to read it."""
    data = path.read_bytes()
    try:
        (length,) = struct.unpack_from("<I", data, 12)
        document = json.loads(data[20 : 20 + length])
    except (struct.error, ValueError):
        return {}
    return document if isinstance(document, dict) else {}


def owner(document: dict, pointer: str) -> str:
    """The names of what a place in the JSON such as /accessors/7/max belongs to, or nothing."""
    match = re.match(r"/(accessors|materials|meshes|nodes)/(\d+)", pointer)
    if not match:
        return ""
    kind, index = match.group(1), int(match.group(2))
    try:
        if kind != "accessors":
            return document[kind][index]["name"]
        return ", ".join(
            mesh["name"]
            for mesh in document["meshes"]
            if any(
                index in (piece.get("indices"), *piece["attributes"].values())
                for piece in mesh["primitives"]
            )
        )
    except (AttributeError, IndexError, KeyError, TypeError):
        return ""


def reason_to_accept(message: dict) -> str:
    """Why something the checker found is all right, from ACCEPTED, or nothing when it isn't."""
    if SEVERITIES[message["severity"]] == "error":
        return ""
    for (code, place), reason in ACCEPTED.items():
        if message["code"] == code and message.get("pointer", "").startswith(place):
            return reason
    return ""


def judge(report: dict, document: dict) -> tuple[bool, list[str]]:
    """Whether a file passes, from the checker's report and the file's own JSON, and what to say."""
    issues = report["issues"]
    counts = [issues[name] for name in COUNTS]
    lines = [", ".join(f"{count} {word}s" for count, word in zip(counts, SEVERITIES))]
    kinds: dict[tuple[str, str], list[dict]] = {}
    for message in issues["messages"]:
        kinds.setdefault((message["code"], reason_to_accept(message)), []).append(message)
    # A report that counts more than it names would hide something.
    passes = len(issues["messages"]) == sum(counts)
    for (code, reason), messages in kinds.items():
        severity = SEVERITIES[messages[0]["severity"]]
        verdict = f"accepted: {reason}" if reason else "FAIL"
        lines.append(f"  {severity} {code}, {len(messages)} times, {verdict}")
        if reason:
            continue
        passes = False
        for message in messages[:SHOWN_PER_KIND]:
            place = message.get("pointer") or f"byte {message.get('offset', '?')}"
            name = owner(document, place)
            lines.append(f"    {place}{f' ({name})' if name else ''}: {message['message']}")
        if len(messages) > SHOWN_PER_KIND:
            lines.append(f"    and {len(messages) - SHOWN_PER_KIND} more")
    return passes, lines


def check_file(checker: Path, path: Path) -> tuple[bool, list[str]]:
    """Whether the checker passes a file, and what to say."""
    result = subprocess.run(
        [checker, "--stdout", path], capture_output=True, text=True, encoding="utf-8", check=False
    )
    # Its exit code can't tell: it is 0 too when the checker itself crashes, but then there is no
    # report.
    try:
        report = json.loads(result.stdout)
    except ValueError:
        return False, ["FAIL: the checker gave no report", result.stderr.strip()]
    return judge(report, read_json_chunk(path))


def check_program(checker: Path, program: Path, folder: Path) -> tuple[bool, list[str]]:
    """Whether a program writes a file into a folder that the checker passes, and what to say."""
    path = folder / f"{program.name}.glb"
    result = subprocess.run([program, path], capture_output=True, text=True, check=False)
    if result.returncode != 0 or not path.is_file():
        output = (result.stdout + result.stderr).strip()
        return False, [f"FAIL: it wrote no file, and ended with {result.returncode}", output]
    passes, lines = check_file(checker, path)
    lines[0] = f"{path.stat().st_size:,} bytes, {lines[0]}"
    return passes, lines


def self_test() -> None:
    """Shows which reports of the checker pass, and that a mesh with a mistake is named."""
    ACCEPTED.clear()
    ACCEPTED.update({("FINE", "/materials/"): "a reason", ("BAD", ""): "none for an error"})
    document = {
        "meshes": [
            {"name": "House", "primitives": [{"attributes": {"POSITION": 0}, "indices": 1}]},
            {"name": "Church", "primitives": [{"attributes": {"POSITION": 2}, "indices": 3}]},
        ]
    }
    cases = [
        ([], True, "0 errors, 0 warnings, 0 infos, 0 hints"),
        ([("BAD", 0, "/accessors/3")], False, "/accessors/3 (Church): what is wrong"),
        ([("ODD", 1, "/meshes/0/primitives/0")], False, "/meshes/0/primitives/0 (House): what is"),
        ([("ODD", 2, "/materials/0")], False, "/materials/0: what is wrong"),
        ([("ODD", 3, "/bufferViews/0")], False, "0 errors, 0 warnings, 0 infos, 1 hints"),
        ([("FINE", 2, "/materials/0")], True, "accepted: a reason"),
        ([("FINE", 2, "/materials/0"), ("FINE", 2, "/meshes/1")], False, "/meshes/1 (Church): what"),
        ([("FINE", 2, "/materials/0"), ("ODD", 1, "/asset")], False, "warning ODD, 1 times, FAIL"),
        ([("ODD", 1, "/accessors/0")] * 7, False, "and 2 more"),
    ]
    for messages, expected, text in cases:
        severities = [severity for _, severity, _ in messages]
        issues: dict = {name: severities.count(i) for i, name in enumerate(COUNTS)}
        issues["messages"] = [
            {"code": code, "severity": severity, "pointer": place, "message": "what is wrong"}
            for code, severity, place in messages
        ]
        passes, lines = judge({"issues": issues}, document)
        assert passes == expected and text in "\n".join(lines), f"{messages}: {passes} {lines}"
    print(f"The check judges each of {len(cases)} reports correctly.")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("programs", type=Path, help=f"the folder that holds {PROGRAMS}")
    parser.add_argument("checker", type=Path, help="the program gltf_validator")
    args = parser.parse_args()

    programs = [
        path.resolve()
        for path in sorted(args.programs.glob(PROGRAMS))
        if path.is_file() and os.access(path, os.X_OK)
    ]
    if not programs:
        print(f"No program called {PROGRAMS} in {args.programs}. Build first.", file=sys.stderr)
        return 1

    failures = 0
    with tempfile.TemporaryDirectory() as folder:
        for program in programs:
            passes, lines = check_program(args.checker.resolve(), program, Path(folder))
            failures += not passes
            print(f"{program.name}: " + "\n".join(lines))

    if failures:
        print(f"\n{failures} of {len(programs)} files failed the glTF checker.", file=sys.stderr)
        return 1
    print(f"\nThe glTF checker passes the files of all {len(programs)} programs.")
    return 0


if __name__ == "__main__":
    sys.exit(self_test() if "--self-test" in sys.argv else main())
