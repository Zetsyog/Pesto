#!/usr/bin/env bash
# Print Markdown release notes for <tag>: commits since the previous tag, grouped by
# conventional-commit type (see .gitmessage).
#
# usage: utilities/release/release_notes.sh <tag>
set -euo pipefail

tag=${1:?usage: $0 <tag>}
prev=$(git describe --tags --abbrev=0 "$tag^" 2>/dev/null || true)
range=${prev:+$prev..}$tag

declare -A sections=()
order=(breaking feat fix perf refactor other)
declare -A titles=(
    [breaking]="Breaking changes" [feat]="Features" [fix]="Fixes"
    [perf]="Performance" [refactor]="Refactoring" [other]="Other changes"
)

while IFS=$'\x1f' read -r hash subject body; do
    hash=${hash//[[:space:]]/}
    [ -n "$hash" ] || continue
    case "$subject" in Merge\ *) continue ;; esac
    line="- $subject ($hash)"
    lower=${subject,,}
    re='^([a-z]+)(\([^)]*\))?(!)?: '
    if [[ $lower =~ $re ]]; then
        type=${BASH_REMATCH[1]}
        if [ -n "${BASH_REMATCH[3]}" ] || [[ $body == *"BREAKING CHANGE"* ]]; then
            type=breaking
        fi
    else
        type=other
    fi
    case "$type" in breaking | feat | fix | perf | refactor) ;; *) type=other ;; esac
    sections[$type]+="$line"$'\n'
done < <(git log --no-merges --format='%h%x1f%s%x1f%b%x1e' "$range" | tr '\n\036' ' \n')

version=${tag#v}
echo "# Pesto $version"
echo
if [[ $tag == *-* ]]; then
    echo "_Pre-release._"
    echo
fi
if [ -n "$prev" ]; then
    echo "Changes since $prev."
else
    echo "First release."
fi
for s in "${order[@]}"; do
    [ -n "${sections[$s]:-}" ] || continue
    echo
    echo "## ${titles[$s]}"
    echo
    printf '%s' "${sections[$s]}"
done
