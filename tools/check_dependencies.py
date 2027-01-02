#!/usr/bin/env python3
"""Fail when a dependency of the library or one of its hosts goes the wrong way (ADR 0002).

The library, lib/: every folder in lib/src/ is a layer, and a file may include headers of its own
layer and of the layers before it in LAYERS. Public headers belong to a layer too, and include only
public ones. Our own private headers are included in quotes, so a private header in angle brackets,
such as <Basics/Hash.hpp>, is a mistake anywhere in lib/.

The hosts, the command-line tool in cli/, the Godot app in app/ and the program that measures the
library's speed in bench/: each sees only the library's public headers, and never another host. An
include in quotes names a file in the host's own folder, an include of <CityGrammar/...> names a
public header, and an include in angle brackets that starts with a private folder of the library
is a mistake. Other includes in angle brackets, such as <vector> and <CLI/CLI.hpp>, are fine. Its
CMake files must not use the target city-grammar-internal, although a comment may name it.

What it doesn't find: it reads the text and never runs CMake or the preprocessor. So a target's name
put together from variables, such as ${name}-internal, and an include directory in lib/src/ get
through in a host's CMake files. An include of <Basics/Hash.hpp> is still a mistake then, but one
of <Hash.hpp>, found through the include directory lib/src/Basics/, or of a macro is not.
"""

import posixpath
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# From the bottom up. Rules reads the notation of a Rule File and needs only Basics. It also holds
# what every reader of TOML shares. SettlementFile writes and reads the text of a Settlement File,
# and needs Rules for its TOML, words and suggestions. The generation steps follow Layout in their
# order (ADR 0004), then Objects, the buildings of a whole Layout in 3D, then Plan, Settlement,
# which runs the steps and draws its Plan, and export at the end. Ground meshes the flat areas and
# trees beside the buildings, and Facades what stands on their walls. They are also the private
# folders of the library, in lib/src/.
LAYERS = [
    "Basics",
    "Rules",
    "SettlementFile",
    "Geometry",
    "Roofs",
    "Buildings",
    "Facades",
    "Ground",
    "Layout",
    "Growth",
    "Blocks",
    "Lots",
    "Placement",
    "Objects",
    "Plan",
    "Settlement",
    "Export",
]

# The layer of each public header in lib/include/CityGrammar/.
PUBLIC_HEADERS = {
    "Buildings.hpp": "Export",
    "Colour.hpp": "Basics",
    "Executor.hpp": "Basics",
    "Export.hpp": "Export",
    "Ground.hpp": "Export",
    "Log.hpp": "Basics",
    "Mesh.hpp": "Basics",
    "Plan.hpp": "Plan",
    "Presets.hpp": "SettlementFile",
    "Progress.hpp": "Basics",
    "Result.hpp": "Basics",
    "RuleFileTrial.hpp": "Settlement",
    "RuleFiles.hpp": "Basics",
    "Settlement.hpp": "Settlement",
    "SettlementFile.hpp": "SettlementFile",
    "SettlementSettings.hpp": "Basics",
    "Sliders.hpp": "Rules",
    "Surroundings.hpp": "Settlement",
    "WhatIsHere.hpp": "Settlement",
}

# The folders of the programs on top of the library.
HOSTS = ("cli", "app", "bench")

INCLUDE = re.compile(r'^\s*#\s*include\s*(?:"([^"]+)"|<([^>]+)>)', re.MULTILINE)

# What keeps a # inside it in CMake, an escape, a string or a bracket argument, or else a comment: a
# bracket comment or one to the line's end. Only the comments go.
CMAKE_ARGUMENT_OR_COMMENT = re.compile(
    r'(\\.|"(?:\\.|[^"\\])*"|\[(=*)\[.*?\]\2\])|#\[(=*)\[.*?\]\3\]|#[^\n]*', re.DOTALL
)
INTERNAL_TARGET = re.compile(r"(?<![\w-])city-grammar-internal(?![\w-])")

# The endings of C++ files, sources and headers.
CPP_SUFFIXES = (".cpp", ".cc", ".cxx", ".hpp", ".h", ".hh", ".hxx", ".ipp", ".inl")


def is_private(angle_header: str) -> bool:
    """Whether a header in angle brackets starts with one of the library's private folders."""
    return angle_header.partition("/")[0] in LAYERS


def library_problems(path: str, text: str) -> list[str]:
    """What is wrong with a file of the library, given as its path below the repo and its text."""
    found = []
    area, _, rest = path.removeprefix("lib/").partition("/")
    public = area == "include"
    name = rest.removeprefix("CityGrammar/")
    layer = PUBLIC_HEADERS.get(name) if public else rest.partition("/")[0]
    if layer not in LAYERS:
        return [f"{path}: has no layer. Give it one in tools/check_dependencies.py."]
    for quoted_header, angle_header in INCLUDE.findall(text):
        if quoted_header:
            if public:
                found.append(f'{path}: a public header includes the private "{quoted_header}"')
                continue
            target = quoted_header.partition("/")[0]
        elif is_private(angle_header):
            if public:
                found.append(f"{path}: a public header includes the private <{angle_header}>")
            else:
                found.append(
                    f"{path}: includes the private <{angle_header}>. Our own go in quotes."
                )
            continue
        elif angle_header.startswith("CityGrammar/"):
            target = PUBLIC_HEADERS.get(angle_header.removeprefix("CityGrammar/"))
        else:
            continue
        header = quoted_header or angle_header
        if target not in LAYERS:
            found.append(f"{path}: includes {header}, which has no layer")
        elif LAYERS.index(target) > LAYERS.index(layer):
            found.append(f"{path}: {layer} must not depend on {target} ({header})")
    return found


def is_cmake(path: str) -> bool:
    """Whether a file holds CMake code."""
    return path.endswith((".cmake", "/CMakeLists.txt"))


def host_cmake_problems(path: str, text: str) -> list[str]:
    """What is wrong with a CMake file of a host, which links city-grammar only."""
    code = CMAKE_ARGUMENT_OR_COMMENT.sub(lambda match: match.group(1) or "", text)
    if INTERNAL_TARGET.search(code):
        return [f"{path}: uses city-grammar-internal. A host links city-grammar only."]
    return []


def host_problems(path: str, text: str, files: dict[str, str]) -> list[str]:
    """What is wrong with a C++ file of a host, which may use only public headers."""
    found = []
    folder = path.partition("/")[0]
    for quoted_header, angle_header in INCLUDE.findall(text):
        if quoted_header:
            target = posixpath.normpath(posixpath.join(posixpath.dirname(path), quoted_header))
            if not target.startswith(f"{folder}/") or target not in files:
                found.append(
                    f'{path}: includes "{quoted_header}", which is not a file in {folder}/'
                )
        elif angle_header.startswith("CityGrammar/"):
            if angle_header.removeprefix("CityGrammar/") not in PUBLIC_HEADERS:
                found.append(f"{path}: includes <{angle_header}>, which is not a public header")
        elif is_private(angle_header):
            found.append(f"{path}: includes <{angle_header}>, a private header of the library")
    return found


def problems(files: dict[str, str]) -> list[str]:
    """What is wrong with these files, given as their paths below the repo and their text."""
    found = []
    for path, text in sorted(files.items()):
        if path.startswith("lib/"):
            found += library_problems(path, text)
        elif is_cmake(path):
            found += host_cmake_problems(path, text)
        else:
            found += host_problems(path, text, files)
    return found


def self_test() -> None:
    """Shows that the check finds each kind of mistake, with layers and headers of its own."""
    global LAYERS, PUBLIC_HEADERS
    LAYERS = ["Low", "High"]
    PUBLIC_HEADERS = {"Low.hpp": "Low", "High.hpp": "High"}
    good = {
        "lib/src/High/A.cpp": (
            '#include "High/A.hpp"\n#include "Low/B.hpp"\n#include <CityGrammar/Low.hpp>\n'
        ),
        "lib/src/High/A.hpp": "",
        "lib/src/Low/B.cpp": '#include "Low/B.hpp"\n#include <vector>\n',
        "lib/src/Low/B.hpp": "",
        "lib/include/CityGrammar/High.hpp": "#include <CityGrammar/Low.hpp>\n",
        "lib/include/CityGrammar/Low.hpp": "#include <vector>\n",
        "cli/Main.cpp": (
            '#include "Options.hpp"\n#include <CityGrammar/High.hpp>\n'
            "#include <CLI/CLI.hpp>\n#include <vector>\n"
        ),
        "cli/Options.hpp": "#include <string>\n",
        "cli/Format/Text.h": '#include "../Options.hpp"\n',
        "cli/CMakeLists.txt": (
            "# It links city-grammar, never city-grammar-internal (ADR 0002).\n"
            "add_executable(tool Main.cpp) #[[ not city-grammar-internal ]]\n"
            'target_link_libraries(tool PRIVATE city-grammar city-grammar-internal-free "#")\n'
        ),
        "app/src/Extension.cpp": (
            '#include "Sink.hpp"\n#include <CityGrammar/Low.hpp>\n#include <godot_cpp/godot.hpp>\n'
        ),
        "app/src/Sink.hpp": "",
        "app/CMakeLists.txt": "target_link_libraries(app PRIVATE city-grammar godot-cpp)\n",
        "bench/Main.cpp": (
            '#include "Table.hpp"\n'
            "#include <CityGrammar/High.hpp>\n"
            "#include <benchmark/benchmark.h>\n"
        ),
        "bench/Table.hpp": "",
        "bench/CMakeLists.txt": "target_link_libraries(bench PRIVATE city-grammar benchmark)\n",
    }
    assert problems(good) == [], problems(good)
    link_internal = "target_link_libraries(tool PRIVATE city-grammar-internal)"
    uses_internal = "uses city-grammar-internal"
    public_low = "lib/include/CityGrammar/Low.hpp"
    public_high = "lib/include/CityGrammar/High.hpp"
    includes_private = "a public header includes the private"
    cases = [
        ("lib/src/Low/B.cpp", '#include "High/A.hpp"', "must not depend on High"),
        ("lib/src/Low/C.hpp", "#include <CityGrammar/High.hpp>", "must not depend on High"),
        ("lib/src/Low/D.cpp", '  # include "Sideways/E.hpp"', "has no layer"),
        ("lib/src/New/F.cpp", "", "has no layer"),
        (public_low, "#include <CityGrammar/High.hpp>", "must not depend on High"),
        (public_high, '#include "High/A.hpp"', includes_private),
        ("lib/include/CityGrammar/New.hpp", "", "has no layer"),
        # Private headers in angle brackets are mistakes, whichever way they go.
        ("lib/src/Low/G.cpp", "#include <High/A.hpp>", "Our own go in quotes"),
        ("lib/src/High/H.cpp", "#include <Low/B.hpp>", "Our own go in quotes"),
        (public_low, "#include <Low/B.hpp>", includes_private),
        ("cli/Main.cpp", '#include "Missing.hpp"', "not a file in cli/"),
        ("cli/Main.cpp", '#include "../lib/src/Low/B.hpp"', "not a file in cli/"),
        ("cli/Main.cpp", '#include "Low/B.hpp"', "not a file in cli/"),
        ("cli/Main.cpp", "#include <CityGrammar/Missing.hpp>", "not a public header"),
        ("cli/Main.cpp", "#include <Low/B.hpp>", "a private header of the library"),
        ("cli/Options.hpp", "#include <High/A.hpp>", "a private header of the library"),
        ("cli/Format/Text.h", "#include <Low/B.hpp>", "a private header of the library"),
        ("cli/CMakeLists.txt", link_internal, uses_internal),
        ("cli/Format/Text.cmake", link_internal, uses_internal),
        ("cli/CMakeLists.txt", '# a comment\nset(hash "#")\n' + link_internal, uses_internal),
        ("cli/CMakeLists.txt", "set(hash [[#]])\n" + link_internal, uses_internal),
        ("cli/CMakeLists.txt", "set(hash \\#)\n" + link_internal, uses_internal),
        ("app/src/Sink.hpp", '#include "../../cli/Options.hpp"', "not a file in app/"),
        ("app/src/Sink.hpp", "#include <Low/B.hpp>", "a private header of the library"),
        ("app/CMakeLists.txt", link_internal, uses_internal),
        ("bench/Table.hpp", "#include <Low/B.hpp>", "a private header of the library"),
        ("bench/Main.cpp", '#include "High/A.hpp"', "not a file in bench/"),
        ("bench/Main.cpp", '#include "../cli/Options.hpp"', "not a file in bench/"),
        ("bench/CMakeLists.txt", link_internal, uses_internal),
        # A string that names the target counts as a use. It can use other words.
        ("cli/CMakeLists.txt", 'message(STATUS "not city-grammar-internal")', uses_internal),
    ]
    for path, text, reason in cases:
        found = problems({**good, path: text})
        correct = len(found) == 1 and found[0].startswith(f"{path}: ") and reason in found[0]
        assert correct, f"{path}: {text}: {found}"
    print(f"The check finds each of {len(cases)} mistakes, and passes correct files.")


def main() -> int:
    paths = [
        path
        for folder in ("lib/include", "lib/src", *HOSTS)
        for path in (ROOT / folder).rglob("*")
        if path.is_file()
        and (path.suffix in CPP_SUFFIXES or (folder in HOSTS and is_cmake(path.as_posix())))
    ]
    files = {path.relative_to(ROOT).as_posix(): path.read_text(encoding="utf-8") for path in paths}
    found = problems(files)
    for problem in found:
        print(problem, file=sys.stderr)
    has_library = any(path.startswith("lib/") for path in files)
    has_hosts = all(f"{host}/CMakeLists.txt" in files for host in HOSTS)
    if not has_library or not has_hosts or found:
        return 1
    print(f"Dependencies go the right way in all {len(files)} files of the library and its hosts.")
    return 0


if __name__ == "__main__":
    sys.exit(self_test() if "--self-test" in sys.argv else main())
