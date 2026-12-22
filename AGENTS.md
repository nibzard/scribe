## Git Commits
- Use [Conventional Commits](https://www.conventionalcommits.org/) format: `<type>(<scope>): <description>`
- Common types: `feat`, `fix`, `docs`, `style`, `refactor`, `perf`, `test`, `chore`
- Examples: `feat(editor): add autosave`, `fix(ui): resolve display crash`, `docs: update README`

## Git hosting
- The host is Forgejo at `https://git.aor.fyi`: `git@git.aor.fyi:nibzard/scribe`. GitHub (`github.com/nibzard/scribe`) is a read-only mirror.
- Before a push, run `git ls-remote --get-url origin`. It must print `git@git.aor.fyi:nibzard/scribe`. If it prints `github.com`, stop and ask.
- A push to `origin` reaches GitHub by the push mirror. Do not push, commit, or open a pull request, an issue or a release on GitHub.
- The `gh` CLI talks to GitHub. Use it to read the mirror only.
- The pull requests before 2026-12-20 are on GitHub only. The new pull requests are on Forgejo.
- A branch or a tag deleted on Forgejo stays on GitHub.
- The host tests run on the GitHub mirror after each push (`.github/workflows/host-tests.yml`). Forgejo has no runner for Actions today.

## Tracker
- Issues, pull requests and releases are on Forgejo. Use `python3 tools/forgejo.py` (`issue`, `pr`, `release`, `label`; run it without arguments for the list).
- The token is in the environment variable `FORGEJO_TOKEN`. Make it in Forgejo: Settings > Applications > Generate token, with the scopes `write:issue` and `write:repository`.
- Without a token, a command stops and prints the address of the page for a browser.
- `ISSUES.md` is a short index. The tracker is the source of truth.

## Releases
Version is defined in `CMakeLists.txt` as `PROJECT_VER`. To create a release:
1. Update `PROJECT_VER` in CMakeLists.txt (use semantic versioning: major.minor.patch)
2. Commit: `git add CMakeLists.txt && git commit -m "chore: bump version to X.Y.Z"`
3. Tag: `git tag -a vX.Y.Z -m "Release vX.Y.Z"`
4. Push tag: `git push origin vX.Y.Z`
5. Create the release on Forgejo: `python3 tools/forgejo.py release create --tag vX.Y.Z --title "Release X.Y.Z" --notes-file <file>`

## Notes
- Lessons learned for bring-up, flashing, logging, and debugging are tracked in `LESSONS_LEARNED.md`. Keep it updated as you make progress.
- Check `LESSONS_LEARNED.md` first when picking a display/driver strategy or debugging black-screen issues.
- Add a short entry to `LESSONS_LEARNED.md` after each debugging session so handoff is painless.
- If storage/SD issues recur, capture the root cause and mitigation steps in `LESSONS_LEARNED.md` before closing the task.
- Task lists live as issues on Forgejo for this repo; create and read them with `python3 tools/forgejo.py issue list` and `python3 tools/forgejo.py issue create` (or the page `https://git.aor.fyi/nibzard/scribe/issues`). The `todo-forgejo` skill has the workflow.
- Keep `DOCS.MD` updated via the `doc-maintainer` skill when refactoring, fixing, or adding features.
- When starting a todo item, use the `feature-workflow` skill to branch, implement, and open a pull request on Forgejo with `python3 tools/forgejo.py pr create`.
