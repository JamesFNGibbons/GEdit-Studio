# Contributing to GEdit Studio

Thanks for helping make GEdit Studio better. Bug reports, ideas, docs and code are all welcome. This guide explains
how to get set up and what a good contribution looks like.

By taking part you agree to follow the [Code of Conduct](CODE_OF_CONDUCT.md).

## Ways to help

- **Report a bug:** open an issue using the *Bug report* template. Include your OS, how to reproduce the bug, and an
  audio file if the problem depends on one.
- **Suggest a feature:** open an issue using the *Feature request* template. Explain the DJ-editing problem it
  solves, not just the feature itself.
- **Fix or build something:** pick an issue labelled `good first issue` or `help wanted`, comment that you're taking
  it, then open a pull request.
- **Before starting a big change** (a new effect family, file format, layer or dependency), open an issue to agree
  the approach first. Larger decisions follow [GOVERNANCE.md](GOVERNANCE.md).

## Getting set up

You need CMake 3.22+, a C++20 compiler (Xcode or Command Line Tools on macOS, MSVC 2022 on Windows, GCC 11+ or
Clang 14+ on Linux), Ninja (recommended), Python 3 and `clang-format`.

```sh
git clone https://github.com/JamesFNGibbons/GEdit-Studio.git
cd GEdit-Studio
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build          # unit tests + source standards check
```

JUCE is downloaded automatically on the first configure.

## Making a change

1. **Branch from `main`.** Name the branch after the change, e.g. `feature/export-wav` or `fix/loop-wrap-click`.
2. **Read [docs/CODING_STANDARDS.md](docs/CODING_STANDARDS.md).** It covers where code goes (layers), how effects and
   file I/O are structured, threading rules, naming and tests.
3. **Create new files with the script.** It writes the licence header, the right namespace and a test stub:
   ```sh
   tools/new_source.py DSP/Effects/Filter/FilterEffect --test
   ```
4. **When you edit an existing file, update its licence header:**
   - set `Modified:` to today
   - if you're not already listed, add an `Author:   Your Name` line below the existing authors

   Never remove or change anyone else's `Author:` line.
5. **Add or update tests.** New behaviour and bug fixes need tests in `Tests/<Layer>/`.
6. **Format and check:**
   ```sh
   clang-format -i <changed .h/.cpp files>
   cmake --build build && ctest --test-dir build
   ```
   The build must have zero warnings and every test must pass.
7. **Commit.** Commits should be small, with an imperative subject line and a short bulleted body. Sign off each
   commit (see below). Don't add AI or tool attribution lines.

## Performance budgets

CI checks that the app stays fast. Benchmarks for the audio callback's render cost, loading a 10-minute file,
tempo and key analysis, and export speed are `juce::UnitTest`s in the `GEditBench` category (`Tests/Bench/`). Plain
`ctest` doesn't run them. Measure them in a Release build:

```sh
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --target GEditTests
build-release/GEditTests_artefacts/Release/GEditTests --bench --budgets Tests/Bench/budgets.json --json bench.json
```

The run prints a table and exits non-zero if any metric breaks its limit in `Tests/Bench/budgets.json`. The CI
`bench` job does the same on macOS and Linux and uploads the JSON. The limits leave plenty of headroom for slow
shared runners, so a broken budget means a real regression. Separately, the `RealtimeSafety` unit test (in plain
`ctest`) fails if the arrangement render or any effect's `process` allocates or frees memory.

## Pull requests

- Keep each PR to one topic. Smaller PRs get reviewed faster.
- Fill in the PR template: what changed, why, how you tested it, and screenshots for UI changes.
- CI and `ctest` must pass. At least one maintainer approval is needed before merging (see
  [GOVERNANCE.md](GOVERNANCE.md)).
- Reply to review comments by pushing new commits; the maintainer may squash them when merging.

## Licensing of contributions (DCO)

GEdit Studio is licensed under the **GNU General Public License v3.0 or later** (see [LICENSE](LICENSE)). You keep
the copyright in your contribution and license it to the project under the same terms.

We use the [Developer Certificate of Origin](https://developercertificate.org/) instead of a CLA. Sign off every
commit to certify that you wrote it, or otherwise have the right to submit it under the project's licence:

```sh
git commit -s -m "Add filter effect"
```

This adds a `Signed-off-by: Your Name <you@example.com>` line. Pull requests with unsigned commits can't be merged.

Keep the licence header in the form shown in the coding standards. Every file lists its authors (see step 4 above),
and the release notes credit each contributor.

## Reporting security issues

Please don't open public issues for security problems. See [SECURITY.md](SECURITY.md).
