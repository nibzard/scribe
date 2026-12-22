---
name: feature-workflow
description: Work on a new feature or fix by creating a branch, implementing changes, and opening a pull request on Forgejo with tools/forgejo.py. Use when picking up a new todo item.
---

# Feature Workflow

## Overview

Create a branch per task, implement the change, and open a pull request on Forgejo. Keep the workflow lightweight and consistent.

Forgejo (`https://git.aor.fyi`) is the host of the repository and of its pull requests. GitHub is a read-only mirror. Do not use the `gh` CLI to open or change a pull request: it talks to GitHub.

## Workflow

### 1) Identify the task

- Confirm the todo item or issue number.
- If needed, note acceptance criteria and key touchpoints.

### 2) Create a branch

- Pull latest default branch:
  - `git fetch origin`
  - `git checkout main`
  - `git pull`
- Create a branch named after the task:
  - `git checkout -b fix/<short-slug>`
  - or `git checkout -b feat/<short-slug>`

### 3) Implement the change

- Make focused changes tied to the task.
- Update docs or tests if required by the task.

### 4) Commit changes

- Use Conventional Commits:
  - `feat(scope): ...`
  - `fix(scope): ...`
- Include only relevant files.

### 5) Push and open the pull request

- Confirm that `origin` is on the host: `git ls-remote --get-url origin`. It must print `git@git.aor.fyi:nibzard/scribe`. If it prints `github.com`, stop and ask.
- Push the branch:
  - `git push -u origin <branch>`
- Write the body of the pull request to a file in UTF-8, outside the repository.
- Create the pull request:
  - `python3 tools/forgejo.py pr create --head <branch> --title "..." --body-file <file>`
  - The output has the number and the address of the pull request.
- Without a token, the command stops and prints an address that starts with `https://git.aor.fyi/nibzard/scribe/compare/main...<branch>`. Open it in a browser to make the pull request.

## PR body template

```
## Summary
<what changed and why>

Fixes #<issue>

## Testing
- <commands or "not run (reason)">

## Checklist
- [ ] Meets acceptance criteria
- [ ] Docs/strings updated if needed
```

On Forgejo, `Fixes #<issue>` closes the issue when the pull request merges.

## Rules of the host

- A push to `origin` goes to Forgejo. The GitHub mirror gets the commit by itself in seconds. Do not push to GitHub.
- The pull requests before 2026-12-20 are on GitHub only. The host did not copy them. The new pull requests are on Forgejo.
- A branch that you delete on Forgejo stays on GitHub. Delete it there too when the branch must go.

## Quality checklist

- Branch name matches task intent.
- Commit message follows Conventional Commits.
- PR references the issue number if applicable.
- PR body includes summary and testing.
- After the command, read the pull request: `python3 tools/forgejo.py pr show <number>`.
