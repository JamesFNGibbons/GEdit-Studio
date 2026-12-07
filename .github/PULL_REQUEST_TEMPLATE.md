## What and why

<!-- What does this change, and what problem does it solve? Link the issue: "Closes #123". -->

## How it was tested

<!-- Tests added or updated, and manual steps. Screenshots or a short clip for UI changes. -->

## Checklist

- [ ] Follows [docs/CODING_STANDARDS.md](../docs/CODING_STANDARDS.md) (right layer, threading rules, reuse)
- [ ] New files created with `tools/new_source.py`; `Modified:` date updated in every edited file
- [ ] Tests added or updated in `Tests/<Layer>/`
- [ ] `clang-format` run on changed files
- [ ] `cmake --build build` has no warnings and `ctest --test-dir build` passes
- [ ] Commits are signed off (`git commit -s`)
