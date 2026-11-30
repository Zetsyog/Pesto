#!/usr/bin/env bash
# Download every pinned dependency of cmake/deps.cmake into <outdir>/<name>.tar.gz, so that a
# source tree with these archives in vendor/ builds without network access.
#
# usage: utilities/release/vendor_deps.sh [outdir]   (default: vendor)
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
outdir=$(mkdir -p "${1:-vendor}" && cd "${1:-vendor}" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

log() { echo "[vendor] $*" >&2; }

cmake -DPESTO_DEPS_LIST=ON -P "$root/cmake/deps.cmake" | while IFS='|' read -r name url rev submodules; do
    dest="$outdir/$name.tar.gz"
    if [ -z "$rev" ]; then
        log "$name: downloading $url"
        mkdir -p "$work/$name"
        archive="$work/$name/$(basename "$url")"
        curl -fsSL --retry 3 -o "$archive" "$url"
        # Re-pack as .tar.gz so every vendored dep has the same name pattern.
        mkdir -p "$work/$name/x"
        cmake -E chdir "$work/$name/x" cmake -E tar xf "$archive"
        (cd "$work/$name/x" && tar -czf "$dest" -- *)
        continue
    fi

    log "$name: $url @ $rev (submodules: $submodules)"
    src="$work/$name/$name"
    mkdir -p "$src"
    git -C "$src" init -q
    git -C "$src" remote add origin "$url"
    if git -C "$src" fetch -q --depth 1 origin "$rev" 2>/dev/null; then
        git -C "$src" -c advice.detachedHead=false checkout -q FETCH_HEAD
    else
        # Some hosts refuse fetching an arbitrary commit: fall back to a full clone.
        log "$name: shallow fetch refused, cloning"
        rm -rf "$src"
        git clone -q "$url" "$src"
        git -C "$src" -c advice.detachedHead=false checkout -q "$rev"
    fi
    if [ "$submodules" = yes ] && [ -f "$src/.gitmodules" ]; then
        git -C "$src" submodule -q update --init --recursive
    fi
    # Keep the working tree as ExternalProject would see it (including empty submodule dirs),
    # minus VCS metadata.
    tar -C "$work/$name" --exclude-vcs -czf "$dest" "$name"
    rm -rf "${work:?}/$name"
done

(cd "$outdir" && sha256sum -- *.tar.gz >SHA256SUMS)
log "done: $(find "$outdir" -name '*.tar.gz' | wc -l) archives in $outdir"
