#!/usr/bin/env bash
# Fail unless the version in CMakeLists.txt matches the release tag.
#
# usage: utilities/release/check_version.sh <tag>   (e.g. v0.2.0 or v0.2.0-rc.1)
set -euo pipefail

tag=${1:?usage: $0 <tag>}
root=$(cd "$(dirname "$0")/../.." && pwd)

field() { sed -nE "s/^set\(PESTO_VERSION_$1 ([^ )]+)\)/\1/p" "$root/CMakeLists.txt"; }
version="$(field MAJOR).$(field MINOR).$(field PATCH)"

if [ "v$version" != "$tag" ]; then
    echo "version mismatch: tag is '$tag' but CMakeLists.txt says '$version'" >&2
    echo "bump PESTO_VERSION_* in CMakeLists.txt, commit, and re-tag (see doc/releasing.md)" >&2
    exit 1
fi
echo "version $version matches tag $tag"
