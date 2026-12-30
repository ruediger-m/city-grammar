"""Puts together docs/rule-file-prompt.md, the prompt that has an AI agent write a Rule File.

It takes the template tools/rule-file-prompt-template.md and puts into it the guide to Rule Files,
docs/rule-files.md, and the Rule File rules/pre_industrial.toml. The guide's headings move down two
levels, so that they stand below the template's, and its HTML comments, which only its test reads,
are left out. Its links to other files of the repository, such as GLOSSARY.md, lead to GitHub, because
the prompt is pasted without them. The prompt is written with LF line ends, so it has the same bytes on every system.

    python tools/make_rule_file_prompt.py             writes the prompt
    python tools/make_rule_file_prompt.py --check     fails when the prompt is out of date
    python tools/make_rule_file_prompt.py --self-test checks that --check finds a change

Line ends don't count for --check. CTest runs --check and --self-test.
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TEMPLATE = ROOT / "tools" / "rule-file-prompt-template.md"
GUIDE = ROOT / "docs" / "rule-files.md"
RULE_FILE = ROOT / "rules" / "pre_industrial.toml"
PROMPT = ROOT / "docs" / "rule-file-prompt.md"
COMMAND = "python tools/make_rule_file_prompt.py"
# Where a link of the guide to another file of the repository leads in the prompt.
REPOSITORY = "https://github.com/ruediger-m/city-grammar/blob/main/"


def read(path: Path) -> str:
    """The text of the file at `path`, in UTF-8, with LF line ends."""
    return path.read_bytes().decode("utf-8").replace("\r\n", "\n")


def guide_for_prompt(guide: str) -> str:
    """The guide with its headings two levels lower, without its HTML comments, and with its links
    to other files of the repository leading to GitHub."""
    lines = []
    in_block = False
    for line in guide.split("\n"):
        if line.startswith("```"):
            in_block = not in_block
        elif not in_block and line.startswith("<!--") and line.rstrip().endswith("-->"):
            continue
        elif not in_block and line.startswith("#"):
            line = "##" + line
        elif not in_block:
            line = line.replace("](../", "](" + REPOSITORY)
        lines.append(line)
    return "\n".join(lines).strip("\n")


def build(template: str, guide: str, rule_file: str) -> str:
    """The prompt made of the texts of the template, the guide and the Rule File."""
    before_guide, after_guide = template.split("{guide}")
    between, after_rule_file = after_guide.split("{rule_file}")
    if not rule_file.endswith("\n"):
        rule_file += "\n"
    return before_guide + guide_for_prompt(guide) + between + rule_file + after_rule_file


def build_from_files() -> str:
    """The prompt made of the files in the repository."""
    return build(read(TEMPLATE), read(GUIDE), read(RULE_FILE))


def up_to_date(prompt: str, expected: str) -> bool:
    """Whether `prompt` is `expected`, whatever its line ends."""
    return prompt.replace("\r\n", "\n") == expected


def check() -> int:
    """0 when the prompt is up to date, else 1 with a message that says what to run."""
    relative = PROMPT.relative_to(ROOT).as_posix()
    if PROMPT.exists() and up_to_date(read(PROMPT), build_from_files()):
        return 0
    print(
        f"{relative} is not what the guide, the template and the Rule File give. Run: {COMMAND}",
        file=sys.stderr,
    )
    return 1


def self_test() -> int:
    """0 when up_to_date tells a changed prompt from a right one, else 1."""
    template = read(TEMPLATE)
    guide = read(GUIDE)
    rule_file = read(RULE_FILE)
    expected = build(template, guide, rule_file)
    changed_rule_file = build(template, guide, rule_file.replace("format = 1", "format = 1 ", 1))
    failures = []
    if not up_to_date(expected, expected):
        failures.append("the prompt itself counts as out of date")
    if not up_to_date(expected.replace("\n", "\r\n"), expected):
        failures.append("the prompt with CRLF line ends counts as out of date")
    if up_to_date(changed_rule_file, expected):
        failures.append("a changed Rule File goes unnoticed")
    if up_to_date(expected + "\n", expected):
        failures.append("a line more goes unnoticed")
    if "<!--" in guide_for_prompt(guide):
        failures.append("an HTML comment of the guide stays in the prompt")
    if "](../" in guide_for_prompt(guide + "\nSee [GLOSSARY.md](../GLOSSARY.md).\n"):
        failures.append("a link to another file of the repository stays relative in the prompt")
    for failure in failures:
        print(f"self-test: {failure}", file=sys.stderr)
    return 1 if failures else 0


def main(arguments: list[str]) -> int:
    if arguments == ["--check"]:
        return check()
    if arguments == ["--self-test"]:
        return self_test()
    if arguments:
        print(f"usage: {COMMAND} [--check | --self-test]", file=sys.stderr)
        return 2
    PROMPT.write_bytes(build_from_files().encode("utf-8"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
