# Pesto docker

| File                | Purpose                                                                |
| ------------------- | ---------------------------------------------------------------------- |
| `debian.dockerfile` | Pesto image: CI test image and release image                           |
| `pluto.dockerfile`  | Pluto `polycc` reference for the benchmark probe (`doc/testing.md`)    |
| `build_and_push.sh` | Builds `debian.dockerfile` and pushes it to the GitLab registry (CI)   |

## Build the image locally

`debian.dockerfile` has two stages:

- `build`: the toolchain, the sources and the build tree. The CI test image is this stage,
  because the test jobs reconfigure and run ctest in `/pesto/build`.
- `release` (the default, last stage): only the installed `pesto`, its shared libraries,
  maxima/SBCL (run by trahrhe) and gcc (pesto runs `gcc -E` on its input). It runs as the
  non-root user `pesto`.

`build_and_push.sh` picks the stage from `PESTO_IMAGE_KIND` (`release` or the CI default).

```bash
# release image
docker build -t pesto:latest -f docker/debian.dockerfile .
docker run -it --rm -v "$PWD:/home/pesto/work" pesto:latest bash
# pesto is on PATH ($PESTO=/usr/local/bin/pesto)

# build/test image
docker build --target build -t pesto:build -f docker/debian.dockerfile .
docker run -it --rm pesto:build bash
# pesto is at $PESTO (/pesto/build/cli/pesto)
```

The build arguments `PESTO_CMAKE_ARGS` (extra CMake options) and `PESTO_BUILD_TARGETS`
(default `all`) select the configuration. The CI test image uses
`-DCMAKE_BUILD_TYPE=Debug -DPESTO_ENABLE_SANITIZERS=ON`; the release image uses
`-DCMAKE_BUILD_TYPE=Release -DPESTO_ENABLE_BENCHMARKS=OFF`.

## Push to the GitLab registry

CI does this with `build_and_push.sh`, which picks the image tag from the pipeline
(branch, merge request, or release tag; see [doc/releasing.md](../doc/releasing.md)).
By hand:

```bash
docker login registry.gitlab.inria.fr
docker build -t registry.gitlab.inria.fr/crossett/pesto:dev -f docker/debian.dockerfile .
docker push registry.gitlab.inria.fr/crossett/pesto:dev
```
