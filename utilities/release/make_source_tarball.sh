#!/usr/bin/env bash
# Build pesto-<version>-full.tar.gz: the sources at <ref> plus the vendored dependency archives,
# buildable offline.
#
# usage: utilities/release/make_source_tarball.sh <ref> [vendor-dir] [outdir]
#   <ref>        tag to archive (vX.Y.Z); the version is the tag without its leading 'v'
#   vendor-dir   output of vendor_deps.sh (default: vendor)
#   outdir       where to write the tarball and its .sha256 (default: dist)
set -euo pipefail

ref=${1:?usage: $0 <ref> [vendor-dir] [outdir]}
vendor=$(cd "${2:-vendor}" && pwd)
outdir=$(mkdir -p "${3:-dist}" && cd "${3:-dist}" && pwd)
version=${ref#v}
name="pesto-$version"
tarball="$outdir/$name-full.tar.gz"

ls "$vendor"/*.tar.gz >/dev/null 2>&1 || { echo "no archives in $vendor, run vendor_deps.sh" >&2; exit 1; }

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

git archive --format=tar --prefix="$name/" "$ref" | tar -C "$work" -xf -
mkdir -p "$work/$name/vendor"
cp "$vendor"/*.tar.gz "$vendor/SHA256SUMS" "$work/$name/vendor/"

tar -C "$work" --owner=0 --group=0 --numeric-owner -czf "$tarball" "$name"
(cd "$outdir" && sha256sum "$(basename "$tarball")" >"$(basename "$tarball").sha256")
echo "$tarball"
