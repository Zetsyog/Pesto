# Two stages:
#   build   : the CI test image. Full toolchain, sources and build tree (tests run from /pesto/build).
#             Build it with `--target build`.
#   release : the default (last) stage. Only the installed pesto and what it needs at runtime.

FROM debian:trixie-slim AS build

# Install dependencies
RUN apt-get update && apt-get install -y \
    bash cmake gcc g++ git make \
    pkgconf libtool autoconf automake \
    libyaml-dev libgmp3-dev \
    bison libbison-dev libfl-dev libmpc-dev \
    libntl-dev libglpk-dev \
    python3 python3-sympy \
    sbcl maxima && \
    rm -rf /var/lib/apt/lists/*

WORKDIR /pesto

# Copy the repository to the container (see .dockerignore)
COPY . .

# Cleanup the build directory (host might have built the project before)
RUN rm -rf build && mkdir -p build

ENV CC=gcc
ENV CXX=g++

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

ENV PESTO=/pesto/build/cli/pesto


FROM debian:trixie-slim AS release

# Runtime: pesto's shared libraries, maxima (run by trahrhe), and gcc (pesto runs
# `gcc -E` on its input; also handy to compile the generated code).
COPY --from=build /pesto-runtime-packages /tmp/pesto-runtime-packages
RUN apt-get update && \
    apt-get install -y --no-install-recommends gcc libc6-dev maxima sbcl \
        $(cat /tmp/pesto-runtime-packages) && \
    rm -rf /var/lib/apt/lists/* /tmp/pesto-runtime-packages

COPY --from=build /usr/local/bin/pesto /usr/local/bin/pesto
RUN pesto --version

RUN useradd --create-home pesto
USER pesto
WORKDIR /home/pesto

ENV PESTO=/usr/local/bin/pesto
