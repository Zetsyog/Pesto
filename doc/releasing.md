# Releasing

Releases are cut from `main` by pushing a tag `vX.Y.Z`, or `vX.Y.Z-rc.N` for a pre-release, to the
GitLab project (`origin`). The tag pipeline runs the normal build and test gate, then the
`release:*` jobs of [.gitlab-ci.yml](../.gitlab-ci.yml).

## Cutting a release

1. Make sure `main` is green.
2. In [CHANGELOG.md](../CHANGELOG.md), give the `unreleased` section its version and date.
3. Set the version in [CMakeLists.txt](../CMakeLists.txt). Drop the `-dev` suffix, or use `0-rc.1`
   for a release candidate:

   ```cmake
   set(PESTO_VERSION_MAJOR 0)
   set(PESTO_VERSION_MINOR 2)
   set(PESTO_VERSION_PATCH 0)
   ```

   `flake.nix` reads the version from there, so there is nothing else to bump.

4. Commit, tag and push:

   ```bash
   git commit -am "chore(release): v0.2.0"
   git tag -a v0.2.0 -m "Pesto 0.2.0"
   git push origin main v0.2.0
   ```

5. After the pipeline succeeds, bump to the next development version
   (`PESTO_VERSION_PATCH 1-dev`, or the next minor) and commit
   `chore(release): start 0.2.1-dev`.

`release:check-version` fails the pipeline when the tag and `CMakeLists.txt` disagree. To retry
after a fix, delete the tag locally and on `origin`, then re-tag the fixed commit.

## What the pipeline publishes

| Job                     | Output                                                                                            |
| ----------------------- | ------------------------------------------------------------------------------------------------- |
| `release:image`         | Release-mode image `$CI_REGISTRY_IMAGE:vX.Y.Z`, plus `:latest` (not for `-rc` tags)                |
| `release:source`        | `pesto-X.Y.Z-full.tar.gz` and `.sha256` in the generic package registry (`packages/generic/pesto/X.Y.Z/`) |
| `release:verify-source` | builds that tarball inside the CI image with `--network none` (it gates the release)              |
| `release:notes`         | `release-notes.md`: commits since the previous tag, grouped by type (see [contributing.md](contributing.md)) |
| `release:publish`       | the GitLab Release, with the notes and links to the tarball, checksum and image                   |

The sanitizer test image of a tag pipeline goes to `$CI_REGISTRY_IMAGE/ci:vX.Y.Z` and never
takes the version tag.

Using the release image:

```bash
docker run --rm -it -v "$PWD:/home/pesto/work" registry.gitlab.inria.fr/crossett/pesto:v0.2.0 bash
# pesto is on PATH ($PESTO=/usr/local/bin/pesto); the image holds no sources or build tree
```

## The full source tarball

Pesto's polyhedral dependencies (isl, polylib, piplib, OpenScop, candl, clan, CLooG, Pluto,
barvinok, trahrhe) and its C++ libraries are normally cloned at configure time. The pinned
sources live in [cmake/deps.cmake](../cmake/deps.cmake). The full tarball ships them under
`vendor/<name>.tar.gz`, and the build uses them automatically instead of the network.

```bash
tar xzf pesto-0.2.0-full.tar.gz && cd pesto-0.2.0
cmake -B build -DPESTO_ENABLE_BENCHMARKS=OFF -DPESTO_ENABLE_BENCH_REGRESSIONS=OFF
cmake --build build -j
```

The system packages listed in the README (GMP, NTL, flex/bison, maxima, ...) are
still required. The PolyBench/NPDP benchmark sources are test-only and are not vendored, so
offline builds need `-DPESTO_ENABLE_BENCH_REGRESSIONS=OFF`. `-DPESTO_VENDOR_DIR=<dir>` points the
build at archives stored elsewhere.

To build the tarball locally:

```bash
utilities/release/vendor_deps.sh vendor                    # vendor/<name>.tar.gz + SHA256SUMS
utilities/release/make_source_tarball.sh v0.2.0 vendor dist
```

## Updating a dependency

Change its pin in [cmake/deps.cmake](../cmake/deps.cmake). The polyhedral libraries are built by
pesto's own CMake files, `cmake/deps/<name>/CMakeLists.txt`, written from the upstream
`Makefile.am` / `configure.ac`. Check them against the new version: the source list, the
generated headers (version numbers, `config.h` values) and the compile definitions. Git
submodules of the dependencies are never fetched.

trahrhe is the exception: it is a CMake project, added as a subproject with its own build
(library only, no install rules, linked to pesto's `barvinok::barvinok`), so a new trahrhe
version needs no change to pesto's CMake files. Update its pin in `flake.nix` too.

## Release notes preview

```bash
utilities/release/release_notes.sh v0.2.0   # or HEAD, before tagging
```
