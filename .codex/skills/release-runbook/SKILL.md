---
name: release-runbook
description: Prepare and publish a release on Forgejo with semantic versioning, updating PROJECT_VER and CHANGELOG, tagging, and tools/forgejo.py to publish. Use after major changes or when asked to cut a release.
---

# Release Runbook

## Overview

Create a new release for this repo by updating semantic versions, maintaining `CHANGELOG`, tagging the release, and publishing it on Forgejo with `python3 tools/forgejo.py`.

Forgejo (`https://git.aor.fyi`) is the host of the repository and of its releases. GitHub is a read-only mirror. Do not use the `gh` CLI to publish: it talks to GitHub, and a release there does not reach the host.

## Workflow

### 1) Pre-flight checks

- Confirm that `origin` is on the host: `git ls-remote --get-url origin`. It must print `git@git.aor.fyi:nibzard/scribe`. If it prints `github.com`, stop and ask.
- Confirm the token: `python3 tools/forgejo.py version`.
- Ensure working tree is clean or changes are intentional.
- Ensure both firmware builds pass: `idf.py build` for the device and the build of the simulator in `README.md`.

### 2) Decide the version (semantic versioning)

- Use `MAJOR.MINOR.PATCH`.
  - **MAJOR**: breaking changes
  - **MINOR**: new features, backward compatible
  - **PATCH**: fixes only
- If unsure, summarize changes and pick the smallest correct bump.

### 3) Update version and changelog

- Update `PROJECT_VER` in `CMakeLists.txt`.
- Update `CHANGELOG.md` (move the changes under "Unreleased" to a new section `X.Y.Z` with the date).
- Keep entries concise and user-facing; group by Added/Changed/Fixed/Breaking.

### 4) Commit the release prep

- Commit `CMakeLists.txt` and `CHANGELOG.md` together.
- Use Conventional Commits, e.g.:
  - `chore: bump version to X.Y.Z`
- Push the commit: `git push origin <branch>`. The release comes from `main`.

### 5) Tag the release

- Create an annotated tag:
  - `git tag -a vX.Y.Z -m "Release vX.Y.Z"`
- Push the tag:
  - `git push origin vX.Y.Z`
- Confirm that the host has the tag: `git ls-remote --tags origin vX.Y.Z`.

### 6) Create the release on Forgejo

- Save the section of the changelog as the notes, in a file in UTF-8 outside the repository.
- Make the release:
  - `python3 tools/forgejo.py release create --tag vX.Y.Z --title "Release X.Y.Z" --notes-file <file>`
- The output has the address of the release.
- To attach the firmware (`build/scribe.bin`), open the address in a browser: Settings of the release > Attach files.

## Quality checklist

- `PROJECT_VER` matches the tag `vX.Y.Z`.
- `CHANGELOG.md` contains the new version section and date.
- Tag is pushed and visible on the host.
- Release notes match the changelog highlights.
- `python3 tools/forgejo.py release list` shows the release.

## Rules of the host

- The push mirror copies the tag to GitHub. It does not copy the release: its notes and its files are on Forgejo only.
- Do not make the release again on GitHub.

## Troubleshooting

- If tag exists, increment the version and retry.
- If the creation of the release fails, read the message of the host, correct the cause, and run the same command again.
- `HTTP 404` for the tag: the tag is not on the host. Push the tag first.
