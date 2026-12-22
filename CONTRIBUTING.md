# Contributing

Thanks for your interest in contributing to Scribe.

## Getting started
- Requires ESP-IDF v5.0+.
- Build with `idf.py build` from the repo root.

## Development guidelines
- Keep changes focused and well-scoped.
- Prefer small, reviewable pull requests.
- Avoid blocking UI paths on I/O; background work should stay off the UI task.
- Keep user-facing copy aligned with `SPECS.md` and `assets/strings/en.json`.

## Testing
- Run the host tests: `make -C test run`. They need no device.
- After a change of a screen, run the tests of the screens: `make -C test ui`. They need the LVGL of `managed_components/`, which `idf.py reconfigure` puts there. `DOCS.MD` has the details.
- Run `idf.py build` for compile validation.
- Add or update tests when behavior changes are non-trivial.
- Run `python3 -m unittest tools/test_forgejo.py` after a change of `tools/forgejo.py`, and
  `python3 -m unittest tools/test_unused_code.py` after a change of `tools/unused_code.py`.
- The configuration of the build compares `sdkconfig` with `sdkconfig.defaults` and the files of
  `managed_components/` with their manifests. Run the two commands by hand after a change of
  `tools/check_sdkconfig.py` or `tools/check_managed_components.py`:
  `python3 -m unittest tools/test_check_sdkconfig.py tools/test_check_managed_components.py`.
- Do not edit a file of `managed_components/` without a change of `docs/patches/managed-components.patch`.
  `DOCS.MD` section 3.14 has the steps.

## Issues and pull requests
- The host is Forgejo: `https://git.aor.fyi/nibzard/scribe`. Open issues and pull requests there. The host needs an account: ask the owner of the repository.
- Push a branch to `origin`. Then open a pull request on the page `https://git.aor.fyi/nibzard/scribe/compare/main...<branch>`, or run `python3 tools/forgejo.py pr create`.
- GitHub (`github.com/nibzard/scribe`) is a read-only mirror. An issue or a pull request there gets no answer.

## Reporting issues
- Open the issue on Forgejo: `https://git.aor.fyi/nibzard/scribe/issues/new`.
- Include device/firmware context, steps to reproduce, and logs if available.

## Code of Conduct
By participating, you agree to follow the Code of Conduct in `CODE_OF_CONDUCT.md`.
