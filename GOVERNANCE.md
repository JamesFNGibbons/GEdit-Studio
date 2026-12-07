# GEdit Studio governance

This document explains how GEdit Studio is run and how decisions are made. It will evolve as the community grows.
Changes to it follow the *Significant decisions* process below.

## Roles

**Project lead.** James Gibbons ([@JamesFNGibbons](https://github.com/JamesFNGibbons)) founded the project and is its
lead. The lead:
- sets the product direction and roadmap
- owns the architecture (the layers in [docs/CODING_STANDARDS.md](docs/CODING_STANDARDS.md))
- makes the final call when consensus can't be reached
- appoints and removes maintainers
- handles releases and security reports
- enforces the [Code of Conduct](CODE_OF_CONDUCT.md)

**Maintainers.** Trusted contributors with write access. Maintainers:
- review and merge pull requests
- triage issues
- uphold the coding standards and the Code of Conduct

Maintainers are listed in `MAINTAINERS.md` once there's more than one.

**Contributors.** Anyone who opens an issue, reviews, writes docs or submits code. No sign-up needed: follow
[CONTRIBUTING.md](CONTRIBUTING.md).

## Becoming a maintainer

A contributor can be nominated by any maintainer after a sustained record of good-quality contributions and
reviews: typically several merged pull requests over a few months that follow the coding standards and show good
judgement. The lead decides after hearing from the existing maintainers.

Maintainers who are inactive for six months may be moved to emeritus status and can return by asking.

## How decisions are made

**Everyday changes** (bug fixes, small features, refactors within a layer):
- decided in the pull request
- need one approving maintainer review and passing CI
- the author doesn't approve their own PR (the lead may merge their own PRs while they are the only maintainer)

**Significant decisions:** open an issue labelled `proposal` describing the problem, the options and a
recommendation. These include:
- new layers or changes to layer dependencies
- new third-party dependencies
- new file formats or changes to saved-project compatibility
- new effect families or framework changes
- licence or governance changes
- removing features

The proposal stays open for at least 7 days for discussion. Maintainers aim for consensus. If there isn't any, the
lead decides and records the reasoning in the issue. Accepted architecture decisions are reflected in
`docs/CODING_STANDARDS.md` in the same change.

**Emergency fixes** (a security problem, or a broken `main` or release): any maintainer may merge a minimal fix
straight away and post a follow-up review afterwards.

## Releases

- The lead (or a maintainer they delegate to) cuts releases from `main`.
- Version numbers follow Semantic Versioning (`MAJOR.MINOR.PATCH`). While the version is below 1.0.0, minor versions
  may include breaking changes, which the release notes call out.
- A release needs a green build and passing tests on every supported platform, and release notes listing changes
  and contributors.
- Saved projects must keep opening in newer versions. Breaking that requires a significant-decision proposal and a
  migration path.

## Code of Conduct

Everyone in project spaces follows the [Code of Conduct](CODE_OF_CONDUCT.md). The project lead enforces it; reports
are handled privately as it describes.

## Licence

GEdit Studio is licensed under the GNU General Public License v3.0 or later. Contributions are accepted under the
same licence using the Developer Certificate of Origin (see [CONTRIBUTING.md](CONTRIBUTING.md)). A change of licence
is a significant decision and requires agreement from the copyright holders affected.
