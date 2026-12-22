---
name: todo-forgejo
description: Create, update, and access the task list of this repository as issues on Forgejo with tools/forgejo.py. Use when asked to research repo context, turn a checklist into issues, or pick up an issue.
---

# Todo Forgejo

## Overview

Forgejo (`https://git.aor.fyi`) is the host of the repository, of its issues, of its pull requests and of its releases. GitHub (`github.com/nibzard/scribe`) is a read-only mirror: the push mirror brings it each commit, but nobody opens or changes an issue, a pull request or a release there.

Turn a task checklist into issues on Forgejo with `python3 tools/forgejo.py`. The tool makes the JSON of each request from files in UTF-8, thus quotes, dashes and line breaks in a title or a body are safe.

Do not use the `gh` CLI for the tracker. It talks to GitHub, and GitHub is the mirror.

## Setup

1. The token is in the environment variable `FORGEJO_TOKEN`. Make it in Forgejo: Settings > Applications > Generate token, with the scopes `write:issue` and `write:repository`. Do not put a token in a file of the repository.
2. Confirm the host and the token: `python3 tools/forgejo.py version`. The command prints the version of the host.
3. The repository comes from the remote `origin`. `FORGEJO_REPO=owner/name` overrides it.

Without a token, each command stops with the address of the page in a browser. It changes nothing.

## Workflow

### 1) Confirm repo and token

- Run `git ls-remote --get-url origin`. It must print `git@git.aor.fyi:nibzard/scribe`.
- Run `python3 tools/forgejo.py version`.

### 2) Quick context scan

- Read `README.md` and `DOCS.MD` to understand architecture and current behavior.
- Read `AGENTS.md` for local workflow rules.
- If tasks mention specific subsystems, skim those folders and files with `rg --files` and `rg "keyword"`.

### 3) Dedupe and plan issues

- List the open issues: `python3 tools/forgejo.py issue list --state open --limit 200`.
- List the closed issues too before you make an issue that can exist: `python3 tools/forgejo.py issue list --state all --limit 200`.
- Read one issue with its comments: `python3 tools/forgejo.py issue show <number>`.
- Create one issue per checklist item unless the user says to consolidate.
- Preserve the checklist title text and punctuation exactly (including any prefix).

### 4) Compose issue content

Use this body template (adjust as needed):

```
## Summary
<1-2 lines on the problem and desired outcome>

## Done when
- <acceptance criteria>
- ...

## Likely touchpoints
- `path/`
- `path/`

## Notes
- <repro hints, edge cases, constraints>
```

Guidelines:
- Copy "Done when" criteria verbatim from the user when provided.
- Keep "Likely touchpoints" focused on concrete paths in the repo.
- Include safety constraints (for example, "save raw Markdown text") in Summary or Notes.

### 5) Create issues safely

1. Write the body to a file in UTF-8, outside the repository.
2. Make the issue with the file: `python3 tools/forgejo.py issue create --title "Exact issue title" --body-file <file>`.
3. Read the address from the output of the command.

Notes:
- The file has the body as it is. No shell sees the text, thus no quote or dash can change it.
- To type the body in a terminal, use `--body-file -` and give the text on the standard input.
- The API takes label numbers, not names: `python3 tools/forgejo.py label list` gives them. Then use `--label <number>`.

### 6) Update issues with comments and update ISSUES.md

- When adding new information to an existing issue, **append it as a comment**: `python3 tools/forgejo.py issue comment <number> --body-file <file>`.
- Do **not** rewrite the original issue body unless the user explicitly asks. Then use `python3 tools/forgejo.py issue edit <number> --body-file <file>` and mention what changed.
- `ISSUES.md` in the root of the repository is a short index. The tracker on Forgejo is the source of truth.
- After a change, update the line of the issue in `ISSUES.md`: `#<number> - <title> - <address on Forgejo> - <state>`.
- Close an issue with `python3 tools/forgejo.py issue close <number> --body-file <file>`. On Forgejo, `Fixes #<issue>` in the body of a pull request closes the issue when the pull request merges.

Example line:

```
#29 - FEAT — Arrow key repeat + word skipping - https://git.aor.fyi/nibzard/scribe/issues/29 - OPEN
```

### 7) Confirm and report

- Read the number and the address from the output of `issue create`.
- Report the issue numbers and titles back to the user.

## Troubleshooting

- Exit status 2 and `FORGEJO_TOKEN is empty`: the machine has no token. The output has the address of the page for a browser.
- Exit status 2 and `The remote origin is on ...`: the machine does not bring `origin` to the host. Stop and report it. Do not use GitHub as a workaround.
- `HTTP 401` or `HTTP 403`: the token is missing, expired, or it has no scope for the command.
- `HTTP 404`: the repository, the number or the branch does not exist, or the token cannot see it.
- `HTTP 422`: Forgejo refused the data. The message of the host says why.
- The command did not reach the host: the host is on the LAN and on the tailnet only.

## Quality checklist

- Ensure the issue title matches the checklist item exactly.
- Ensure the body includes Summary, Done when, and Likely touchpoints.
- Ensure acceptance criteria are explicit and testable.
- Ensure each issue is independent unless the user asked to group items.
- After the command, show the issue with `issue show <number>` and compare the title and the body with the checklist.

## History of the tracker

- The repository moved from GitHub to Forgejo on 2026-12-20. The issues kept their numbers.
- The pull requests before that date are on GitHub only, in the mirror. For example PR #42 and PR #48. The new pull requests are on Forgejo.
- The bodies of issues #32, #33, #34, #36, #37 and #38 hold the text of issue #39. A shell command put the wrong text in them when they were made. Their titles and comments are correct. `docs/plans/remediation.md`, step 12, has the work. Repair the bodies with `issue edit` when the user asks.
