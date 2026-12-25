# Phase 53 — Formatter and linter configuration

Date: 2026-12-25. Scope: add repository-level formatter/linter configuration
for the C++ runtime and the Python oracle/tooling so agent and human diffs use
the same conventions.

## Configuration files

- `.clang-format` — Google base style, `ColumnLimit: 100`, `SortIncludes: false`
  (existing source keeps its hand-grouped includes; formatting changes stay
  structural rather than reordering includes).
- `pyproject.toml`:
  - `[tool.ruff]` — Python 3.10 target, 100-column limit, excludes build /
    third-party / venv / saves directories.
  - `[tool.ruff.lint]` — `E4`, `E7`, `E9`, `F`, `I` (pyflakes + import sorting).
  - `[tool.mypy]` — Python 3.10, `mypy_path = "src"`, `ignore_missing_imports`,
    `files = ["src"]`; 23 legacy modules that predate typing are temporarily in
    `ignore_errors` overrides so the remaining 65 source files are checked and
    new modules are covered. Remove entries as those modules are cleaned.
  - optional `dev` dependency group (`pytest`, `ruff`, `mypy`, `pre-commit`).
- `.pre-commit-config.yaml` — `clang-format` (`mirrors-clang-format`
  v23.1.8, excludes `native/third_party/`), `ruff-check --fix`, `ruff-format`,
  and a local `mypy` hook using the config above.

## Baseline cleanup

- `ruff check --fix .` plus small manual fixes clean the existing Python tree
  (78 findings): unused imports/variables, lambda assignments rewritten as
  `def`, shadowed `struct` loop variable renamed, import sorting. Behaviour
  unchanged; `pytest` remains 485 passed / 17 skipped.
- `mypy --config-file pyproject.toml` succeeds on the checked source files
  (65 files; legacy overrides in pyproject).
- `pre-commit validate-config .pre-commit-config.yaml` succeeds.
- Existing C++/Python files were **not** mass-reformatted in this change;
  hooks format files as they are touched. `ruff format --check` still reports
  about 139 unformatted existing Python files and clang-format would rewrite
  legacy C++ files on first touch; a separate all-files format commit can be
  done when desired without mixing it into later functional changes.

## Commands

```bash
.venv/bin/python -m pip install -e ".[dev]"
.venv/bin/ruff check .
.venv/bin/ruff format path/to/file.py
clang-format -i native/src/path/file.cpp
.venv/bin/mypy --config-file pyproject.toml
.venv/bin/pre-commit run --files <changed files>
```

Validation: `.venv/bin/ruff check .` clean, `mypy` clean, pytest 485 passed /
17 skipped, ctest 45/45 unchanged after the Python lint cleanup.
