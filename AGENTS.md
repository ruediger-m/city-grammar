City Grammar generates Settlements from rules that differ by Era. It is in planning: there is no code, build or test yet.

## Before you work

- Use the terms in [GLOSSARY.md](GLOSSARY.md), in code, issues and documents. Architecture decisions go in `docs/adr/`.
- This repo is public. Never name or link private repos, and never write personal data into files, issues or commits.
- The factory workflows in `.github/workflows/` and `.sandcastle/` still hold steps and prompts from the TypeScript course project they came from. They are switched off until they are adapted to C++.

## Agent skills

### Issue tracker

Issues and specs live as GitHub issues on `ruediger-m/city-grammar`, managed with the `gh` CLI. See [docs/agents/issue-tracker.md](docs/agents/issue-tracker.md).

### Domain docs

Single context: one `GLOSSARY.md` and `docs/adr/` at the repo root.
