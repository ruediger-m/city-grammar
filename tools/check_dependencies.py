#!/usr/bin/env python3
"""Fail when a dependency inside the library goes the wrong way (ADR 0002).

Every folder in lib/src/ is a layer, and a file may include headers of its own layer and of the
layers before it in LAYERS. Public headers belong to a layer too, and include only public ones.
"""

import re
import sys
from pathlib import Path

LIB = Path(__file__).resolve().parent.parent / "lib"

# From the bottom up. The generation steps follow Layout in their order (ADR 0004), then Plan, and
# export at the end.
LAYERS = ["Basics", "Geometry", "Roofs", "Layout", "Blocks", "Plan"]

# The layer of each public header in lib/include/CityGrammar/.
PUBLIC_HEADERS = {
    "Colour.hpp": "Basics",
    "Executor.hpp": "Basics",
    "Log.hpp": "Basics",
    "Plan.hpp": "Plan",
    "Result.hpp": "Basics",
}

INCLUDE = re.compile(r'^\s*#\s*include\s*(?:"([^"]+)"|<CityGrammar/([^>]+)>)', re.MULTILINE)


def problems(files: dict[str, str]) -> list[str]:
    """What is wrong with these files, given as their paths below lib/ and their text."""
    found = []
    for path, text in sorted(files.items()):
        area, _, rest = path.partition("/")
        public = area == "include"
        name = rest.removeprefix("CityGrammar/")
        layer = PUBLIC_HEADERS.get(name) if public else rest.partition("/")[0]
        if layer not in LAYERS:
            found.append(f"lib/{path}: has no layer. Give it one in tools/check_dependencies.py.")
            continue
        for private_header, public_header in INCLUDE.findall(text):
            if private_header:
                if public:
                    found.append(f'lib/{path}: a public header includes the private "{private_header}"')
                    continue
                target = private_header.partition("/")[0]
            else:
                target = PUBLIC_HEADERS.get(public_header)
            header = private_header or public_header
            if target not in LAYERS:
                found.append(f"lib/{path}: includes {header}, which has no layer")
            elif LAYERS.index(target) > LAYERS.index(layer):
                found.append(f"lib/{path}: {layer} must not depend on {target} ({header})")
    return found


def self_test() -> None:
    """Shows that the check finds each kind of mistake, with layers and headers of its own."""
    global LAYERS, PUBLIC_HEADERS
    LAYERS = ["Low", "High"]
    PUBLIC_HEADERS = {"Low.hpp": "Low", "High.hpp": "High"}
    good = {
        "src/High/A.cpp": '#include "High/A.hpp"\n#include "Low/B.hpp"\n#include <CityGrammar/Low.hpp>\n',
        "src/Low/B.cpp": '#include "Low/B.hpp"\n#include <vector>\n',
        "include/CityGrammar/High.hpp": "#include <CityGrammar/Low.hpp>\n",
    }
    assert problems(good) == [], problems(good)
    for path, text in {
        "src/Low/B.cpp": '#include "High/A.hpp"',
        "src/Low/C.hpp": "#include <CityGrammar/High.hpp>",
        "src/Low/D.cpp": '  # include "Sideways/E.hpp"',
        "src/New/F.cpp": "",
        "include/CityGrammar/Low.hpp": "#include <CityGrammar/High.hpp>",
        "include/CityGrammar/High.hpp": '#include "High/A.hpp"',
        "include/CityGrammar/New.hpp": "",
    }.items():
        assert len(problems({path: text})) == 1, f"missed: {path}: {text}"
    print("The check finds every kind of mistake.")


def main() -> int:
    files = {
        path.relative_to(LIB).as_posix(): path.read_text(encoding="utf-8")
        for folder in ("include", "src")
        for path in (LIB / folder).rglob("*.[ch]pp")
    }
    found = problems(files)
    for problem in found:
        print(problem, file=sys.stderr)
    if not files or found:
        return 1
    print(f"Dependencies go one way in all {len(files)} files of the library.")
    return 0


if __name__ == "__main__":
    sys.exit(self_test() if "--self-test" in sys.argv else main())
