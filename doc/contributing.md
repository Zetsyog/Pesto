<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/pesto-logo/pesto-banner-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="assets/pesto-logo/pesto-banner-light.svg">
  <img alt="pesto" src="assets/pesto-logo/pesto-banner-light.svg" width="160">
</picture>

# Contributing

## Commit messages

Commits follow [Conventional Commits](https://www.conventionalcommits.org/):

```
<type>(<scope>): <imperative summary, no trailing period>

<body: what changed and why, wrapped at 72 columns>

<footer: Refs: #123 / BREAKING CHANGE: ...>
```

- **Subject**: 72 characters at most, imperative mood ("add", not "added"), no trailing period.
- **One logical change per commit**, so one subject line. Two unrelated fixes means two commits.
- **Body**: explain the motivation and the trade-offs, not a replay of the diff. Bullets are
  fine for multi-part changes. See `5db6439` (`perf(codegen): use Fourier-Motzkin convex hull
  in CLooG`) for a good example.
- **Breaking changes**: add `!` after the type/scope (`feat(cli)!: ...`), and/or a
  `BREAKING CHANGE:` footer.

| Type       | Use for                                          | CHANGELOG.md section  |
| ---------- | ------------------------------------------------ | --------------------- |
| `feat`     | new user-visible feature or option               | Features              |
| `fix`      | bug fix                                          | Fixes                 |
| `perf`     | performance improvement with the same output     | Performance           |
| `refactor` | code change with no behaviour change             | Refactoring           |
| `test`     | tests, benchmark harness                         | Tests                 |
| `docs`     | documentation only                               | Documentation         |
| `build`    | CMake, dependencies, patches, toolchain          | Build                 |
| `ci`       | GitLab CI, CI docker images                      | CI                    |
| `style`    | formatting only (clang-format, whitespace)       | Style                 |
| `chore`    | maintenance                                      | Miscellaneous         |

A commit with a `BREAKING CHANGE:` footer goes to the "Breaking changes" section at the top, and
a `!` commit is marked **breaking** in its section. Commits that do not follow this format are
left out of [CHANGELOG.md](../CHANGELOG.md), as are the release commits (`chore(release): ...`,
`chore: start X.Y.Z development`) made by
[utilities/release/release.sh](../utilities/release/release.sh) (see [releasing.md](releasing.md)).

Scopes are optional, lowercase and kebab-case. Reuse an existing one when it fits:
`tpz-tiling`, `param-tiling`, `skew`, `codegen`, `clast`, `cli`, `cmake`, `polyhedral`, `tests`, `benchmarks`,
`docker`, `ci`, `release`. Write `tpz-tiling`, not `TpzTiling`.

### Setup

Enable the template (pre-fills the editor with these rules) and the `commit-msg` hook (rejects a
malformed subject) once per clone:

```bash
git config commit.template .gitmessage
git config core.hooksPath utilities/git-hooks
```

The hook checks the type, the scope syntax, the trailing period and the 72-character limit. It
lets `Merge`, `Revert`, `fixup!` and `squash!` commits through. Bypass it in an emergency with
`git commit --no-verify`.

## Code style

Names, files and headers follow [conventions.md](conventions.md). Before a merge request, run
`utilities/format.sh` (clang-format on `lib/`, `cli/` and `test/GTest/`; `--check` only lists
the files it would change), `cmake-format` and `utilities/check-style.sh build`. CI runs
`utilities/format.sh --check` with clang-format 21.1.8 (`test:format`) and `check-style.sh`
(`test:style`).
