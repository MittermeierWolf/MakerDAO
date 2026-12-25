# Phase 57 — Fix GitHub Actions checkout for the SHA-256 repository

Date: 2026-12-25. Scope: both CI jobs failed in `actions/checkout@v4` with
`fatal: couldn't find remote ref <64-hex sha>`.

## Root cause

This repository uses Git's SHA-256 object format
(`extensions.objectFormat = sha256`; local and GitHub `master` commit
`fc0bd9e...` is 64 hex characters). `actions/checkout@v4` initialises a
SHA-1 local repository with plain `git init` and then cannot fetch 64-hex
commits from the SHA-256 remote. The Linux Release (Python 3.10) and
Sanitizers/fuzz jobs both failed at their first checkout step for that reason,
not because of the native build.

SHA-256 checkout support landed in `actions/checkout` v6.0.3 (actions/checkout
PR #2439): the action detects the target object format and runs
`git init --object-format=sha256` before fetching. v7.0.1 is the current
release (tag `v7` resolves to `3d3c42e5aac5ba805825da76410c181273ba90b1`).

## Change

- `.github/workflows/ci.yml`: both `actions/checkout@v4` steps now use
  `actions/checkout@v7` (added a short comment explaining the SHA-256
  requirement). `actions/setup-python@v5` is unchanged.
- Verified locally that the workflow YAML parses (`yaml.safe_load`) and both
  jobs use `actions/checkout@v7`; the same fetch succeeds in a clean
  `--object-format=sha256` repository (`git fetch --depth=1 origin
  +<64-hex-sha>:refs/remotes/origin/master`, exit 0).

## Required manual step

The workflow file must be pushed to GitHub for the next run to use v7. The
local `master` is still ahead of `origin/master`; pushing is left to the user
(no remote push from the workspace).
