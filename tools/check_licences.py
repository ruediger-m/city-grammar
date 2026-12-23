#!/usr/bin/env python3
"""Fail when the licence of an installed vcpkg port is not on the allow-list.

Reads the SPDX licence expression that vcpkg records for every installed port
(<installed>/<triplet>/share/<port>/vcpkg.spdx.json) and checks it against
tools/licence-allowlist.txt. Run it after a configure, which installs the ports:

    python tools/check_licences.py out/build/linux/vcpkg_installed
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

DEFAULT_ALLOWLIST = Path(__file__).with_name("licence-allowlist.txt")


def read_allowlist(path: Path) -> tuple[set[str], set[str], dict[str, str]]:
    licenses: set[str] = set()
    exceptions: set[str] = set()
    reviewed: dict[str, str] = {}
    section = None
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1]
        elif section == "licenses":
            licenses.add(line)
        elif section == "exceptions":
            exceptions.add(line)
        elif section == "reviewed":
            port, _, note = line.partition("=")
            reviewed[port.strip()] = note.strip()
        else:
            raise SystemExit(f"{path}: line outside a known section: {raw!r}")
    return licenses, exceptions, reviewed


class Expression:
    """A tiny SPDX license expression evaluator: AND, OR, WITH and parentheses."""

    def __init__(self, text: str, licenses: set[str], exceptions: set[str]):
        self.tokens = re.findall(r"\(|\)|[^\s()]+", text)
        self.pos = 0
        self.licenses = licenses
        self.exceptions = exceptions

    def allowed(self) -> bool:
        result = self._or()
        if self.pos != len(self.tokens):
            raise ValueError(f"unexpected {self.tokens[self.pos]!r}")
        return result

    def _peek(self) -> str | None:
        return self.tokens[self.pos] if self.pos < len(self.tokens) else None

    def _next(self) -> str:
        token = self._peek()
        if token is None:
            raise ValueError("unexpected end of expression")
        self.pos += 1
        return token

    def _or(self) -> bool:
        result = self._and()
        while self._peek() == "OR":
            self._next()
            result = self._and() or result
        return result

    def _and(self) -> bool:
        result = self._with()
        while self._peek() == "AND":
            self._next()
            result = self._with() and result
        return result

    def _with(self) -> bool:
        result = self._atom()
        if self._peek() == "WITH":
            self._next()
            result = self._next() in self.exceptions and result
        return result

    def _atom(self) -> bool:
        token = self._next()
        if token == "(":
            result = self._or()
            if self._next() != ")":
                raise ValueError("missing ')'")
            return result
        return token in self.licenses


def port_license(spdx_file: Path) -> str | None:
    document = json.loads(spdx_file.read_text(encoding="utf-8"))
    for package in document.get("packages", []):
        if package.get("SPDXID") == "SPDXRef-port":
            license_text = package.get("licenseConcluded")
            if license_text and license_text != "NOASSERTION":
                return license_text
    return None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("installed", type=Path,
                        help="vcpkg's installed tree, such as out/build/<preset>/vcpkg_installed")
    parser.add_argument("--allowlist", type=Path, default=DEFAULT_ALLOWLIST)
    args = parser.parse_args()

    licenses, exceptions, reviewed = read_allowlist(args.allowlist)
    spdx_files = sorted(args.installed.glob("*/share/*/vcpkg.spdx.json"))
    if not spdx_files:
        print(f"No installed vcpkg ports found under {args.installed}", file=sys.stderr)
        return 1

    failures = 0
    seen: set[str] = set()
    for spdx_file in spdx_files:
        port = spdx_file.parent.name
        if port in seen:
            continue
        seen.add(port)
        license_text = port_license(spdx_file)
        if port in reviewed:
            verdict, shown = "ok (reviewed)", reviewed[port]
        elif license_text is None:
            verdict, shown = "FAIL: no SPDX license; review it and list it under [reviewed]", "-"
        else:
            shown = license_text
            try:
                ok = Expression(license_text, licenses, exceptions).allowed()
            except ValueError as error:
                ok = False
                shown = f"{license_text} (unparsable: {error})"
            verdict = "ok" if ok else "FAIL: not on the allow-list"
        failures += verdict.startswith("FAIL")
        print(f"{port:<24} {shown:<40} {verdict}")

    if failures:
        print(f"\n{failures} port(s) failed the license check ({args.allowlist}).", file=sys.stderr)
        return 1
    print(f"\nAll {len(seen)} ports use allowed licenses.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
