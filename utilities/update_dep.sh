#!/usr/bin/env bash
# Update a pin of cmake/deps.json (read by cmake/deps.cmake and flake.nix) and recompute its Nix
# hash.
#
# usage: utilities/update_dep.sh <name> [<rev>]   set <name>'s rev (a branch name is resolved to
#                                                 its current commit) and recompute its hash
#        utilities/update_dep.sh --all            recompute every hash, revs unchanged
#
# Needs jq, git and nix.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
deps="$root/cmake/deps.json"

log() { echo "[update_dep] $*" >&2; }

# set_field <name> <key> <value>
set_field() {
    local tmp
    tmp=$(mktemp)
    jq --indent 2 --arg n "$1" --arg k "$2" --arg v "$3" '.[$n][$k] = $v' "$deps" >"$tmp"
    mv "$tmp" "$deps"
}

# update <name> [<rev>]
update() {
    local name=$1 rev=${2:-} git url hash sha
    if ! jq -e --arg n "$name" 'has($n)' "$deps" >/dev/null; then
        log "unknown dependency '$name'"
        exit 1
    fi
    git=$(jq -r --arg n "$name" '.[$n].git // empty' "$deps")
    url=$(jq -r --arg n "$name" '.[$n].url // empty' "$deps")

    if [ -n "$git" ]; then
        if [ -n "$rev" ]; then
            # Pin branches by commit; tags and shas are kept as given
            sha=$(git ls-remote "$git" "refs/heads/$rev" | cut -f1)
            if [ -n "$sha" ]; then
                log "$name: branch $rev is at $sha"
                rev=$sha
            fi
            set_field "$name" rev "$rev"
        fi
        rev=$(jq -r --arg n "$name" '.[$n].rev' "$deps")
        log "$name: hashing $git at $rev"
        hash=$(nix run nixpkgs#nix-prefetch-git -- --quiet --url "$git" --rev "$rev" | jq -r .hash)
    else
        if [ -n "$rev" ]; then
            log "$name is a URL download: edit its url in $deps, then rerun without a rev"
            exit 1
        fi
        log "$name: hashing $url"
        hash=$(nix hash convert --hash-algo sha256 --to sri \
            "$(nix-prefetch-url --unpack --type sha256 "$url" 2>/dev/null)")
    fi
    set_field "$name" hash "$hash"
    log "$name: $hash"
}

case "${1:-}" in
"" | -h | --help)
    sed -n '2,9p' "$0" | sed 's/^# \{0,1\}//'
    exit 0
    ;;
--all)
    for name in $(jq -r 'keys_unsorted[]' "$deps"); do
        update "$name"
    done
    ;;
*)
    update "$@"
    ;;
esac
