# Two stages:
#   build   : the CI test image. Full toolchain, sources and build tree (tests run from /pesto/build).
#             Build it with `--target build`.
#   release : the default (last) stage. Only the installed pesto and what it needs at runtime.

FROM debian:trixie-slim AS build

# Install dependencies
RUN apt-get update && apt-get install -y \
    bash cmake gcc g++ git make ninja-build \
    pkgconf libtool autoconf automake \
    libyaml-dev libgmp3-dev \
    bison libbison-dev libfl-dev libmpc-dev \
    libntl-dev libglpk-dev \
    python3 python3-sympy \
    clang-tidy && \
    rm -rf /var/lib/apt/lists/*

WORKDIR /pesto

# Copy the repository to the container (see .dockerignore)
COPY . .

# Cleanup the build directory (host might have built the project before)
RUN rm -rf build && mkdir -p build

ENV CC=gcc
ENV CXX=g++
# Ninja for every CMake run in this image (the build here, and the CI jobs that reconfigure).
ENV CMAKE_GENERATOR=Ninja

# Build the project. CI passes its test configuration (Debug + sanitizers) here,
# so the test jobs run on this build instead of rebuilding pesto.
ARG PESTO_CMAKE_ARGS=""
ARG PESTO_BUILD_TARGETS="all"
RUN cmake -B build ${PESTO_CMAKE_ARGS} && cmake --build ./build -j"$(nproc)" --target ${PESTO_BUILD_TARGETS}

# Install the pesto command (the only install rule) and record the Debian packages
# that provide its shared libraries, for the release stage.
RUN cmake --install build --prefix /usr/local && \
    ldd /usr/local/bin/pesto | awk '$2 == "=>" && $3 ~ /^\// { print $3 }' | xargs -r realpath | \
    xargs -r dpkg -S | cut -d: -f1 | sort -u > /pesto-runtime-packages && \
    cat /pesto-runtime-packages

# Licence texts of the libraries linked statically into pesto (barvinok is GPL, so the image is
# a GPL distribution: see THIRD_PARTY.md). The release stage ships them with the binary.
RUN for d in barvinok trahrhe pluto isl polylib osl cloog piplib candl clan muparser spdlog json; do \
        mkdir -p "/licenses/$d" && \
        find "build/_deps/$d-src" -maxdepth 1 -type f \( -iname 'LICENSE*' -o -iname 'COPYING*' \) \
            -exec cp {} "/licenses/$d/" \; && \
        [ -n "$(ls -A "/licenses/$d")" ] || { echo "no licence file for $d" >&2; exit 1; }; \
    done

ENV PESTO=/pesto/build/cli/pesto


FROM debian:trixie-slim AS release

LABEL org.opencontainers.image.licenses="GPL-3.0-or-later" \
      org.opencontainers.image.source="https://gitlab.inria.fr/crossett/pesto" \
      org.opencontainers.image.description="Pesto, a polyhedral loop nest optimizer"

# Runtime: pesto's shared libraries and gcc (pesto runs
# `gcc -E` on its input; also handy to compile the generated code).
COPY --from=build /pesto-runtime-packages /tmp/pesto-runtime-packages
RUN apt-get update && \
    apt-get install -y --no-install-recommends gcc libc6-dev \
    $(cat /tmp/pesto-runtime-packages) && \
    rm -rf /var/lib/apt/lists/* /tmp/pesto-runtime-packages

COPY --from=build /usr/local/bin/pesto /usr/local/bin/pesto
RUN pesto --version

# Licences and source offer, kept with the binary (see THIRD_PARTY.md).
COPY --from=build /pesto/LICENSE /pesto/THIRD_PARTY.md /usr/share/doc/pesto/
COPY --from=build /licenses /usr/share/doc/pesto/licenses
RUN ln -s /usr/share/common-licenses/GPL-3 /usr/share/doc/pesto/GPL-3 && \
    printf 'This image is distributed under the GNU GPL v3 or later (see THIRD_PARTY.md).\nThe corresponding source code (pesto and every library it links) is the\npesto-<version>-full.tar.gz asset of the matching release:\nhttps://gitlab.inria.fr/crossett/pesto/-/releases\n' \
        > /usr/share/doc/pesto/SOURCE

RUN useradd --create-home pesto
USER pesto
WORKDIR /home/pesto

ENV PESTO=/usr/local/bin/pesto
