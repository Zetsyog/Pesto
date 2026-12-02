#!/usr/bin/env bash
# Fail unless the release tag matches the VERSION file of the tagged commit, and
# CHANGELOG.md of that commit starts with the tag's section (see release.sh).
#
# usage: utilities/release/check_version.sh <tag>   (e.g. v1.0.0 or v1.0.0-rc.1)
set -euo pipefail

tag=${1:?usage: $0 <tag>}
[[ "$tag" =~ ^v[0-9]+\.[0-9]+\.[0-9]+(-rc\.[1-9][0-9]*)?$ ]] || {
    echo "'$tag' is not a vX.Y.Z or vX.Y.Z-rc.N tag" >&2
    exit 1
}
version=${tag#v}
cd "$(git rev-parse --show-toplevel)"

tagged_version="$(git show "$tag:VERSION")"
if [ "$tagged_version" != "$version" ]; then
    echo "version mismatch: VERSION is '$tagged_version' in $tag, expected '$version'" >&2
    echo "prepare releases with utilities/release/release.sh (see doc/releasing.md)" >&2
    exit 1
fi

latest="$(git show "$tag:CHANGELOG.md" | grep -m1 '^## \[' || true)"
if [[ "$latest" != "## [$version]"* ]]; then
    echo "CHANGELOG.md of $tag starts with '$latest', expected '## [$version]'" >&2
    exit 1
fi
echo "VERSION and CHANGELOG.md match tag $tag"
