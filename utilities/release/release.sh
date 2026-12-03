#!/usr/bin/env bash
# Release helper (see doc/releasing.md). Nothing is pushed: the push commands are
# printed at the end.
#
#   utilities/release/release.sh prepare X.Y.Z       on main: VERSION, CHANGELOG.md,
#                                                    nix flake check, release commit, tag vX.Y.Z
#   utilities/release/release.sh prepare X.Y.Z-rc.N  the same for a release candidate
#   utilities/release/release.sh start-dev X.Y.Z     on dev: merge main, VERSION = X.Y.Z-dev
set -euo pipefail

REMOTE="${PESTO_RELEASE_REMOTE:-origin}"
MIRROR="${PESTO_RELEASE_MIRROR:-github}"

die() {
    echo "release: $*" >&2
    exit 1
}

usage() {
    sed -n '2,8p' "$0" | sed 's/^# \{0,1\}//' >&2
    exit 2
}

check_version() {
    [[ "$1" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] ||
        die "'$1' is not a version (expected X.Y.Z)"
}

# X.Y.Z, or X.Y.Z-rc.N for a release candidate
check_release_version() {
    [[ "$1" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-rc\.[1-9][0-9]*)?$ ]] ||
        die "'$1' is not a version (expected X.Y.Z or X.Y.Z-rc.N)"
}

check_branch() {
    local branch
    branch="$(git symbolic-ref --quiet --short HEAD)" ||
        die "detached HEAD: check out $1"
    [[ "$branch" == "$1" ]] || die "on branch '$branch', expected '$1'"
}

check_clean() {
    [[ -z "$(git status --porcelain)" ]] ||
        die "the working tree is not clean (commit or stash first)"
}

check_up_to_date() {
    local branch="$1"
    git fetch --quiet "$REMOTE" "$branch" ||
        die "cannot fetch $REMOTE/$branch"
    [[ "$(git rev-parse HEAD)" == "$(git rev-parse "$REMOTE/$branch")" ]] ||
        die "$branch differs from $REMOTE/$branch (pull or push first)"
}

need() {
    command -v "$1" >/dev/null ||
        die "$1 not found (run in the dev shell: nix develop)"
}

# Insert release-notes/X.Y.Z.md (written by hand) at the top of the X.Y.Z
# section of CHANGELOG.md, before the entries generated from the commits.
# Fails if the section does not exist.
insert_notes() {
    # a release candidate uses the notes of its final version
    local version="$1" notes="release-notes/${1%%-*}.md"
    [[ -f "$notes" ]] || return 0
    local tmp
    tmp="$(mktemp)"
    if ! awk -v heading="## [$version]" -v notes="$notes" '
        !done && index($0, heading) == 1 {
            print
            print ""
            while ((getline line < notes) > 0) print line
            done = 1
            next
        }
        { print }
        END { exit !done }
    ' CHANGELOG.md >"$tmp"; then
        rm -f "$tmp"
        return 1
    fi
    # keep the permissions of CHANGELOG.md (mktemp creates 0600 files)
    cat "$tmp" >CHANGELOG.md
    rm -f "$tmp"
    echo "release: inserted $notes into CHANGELOG.md"
}

prepare() {
    local version="$1" tag="v$1"
    check_release_version "$version"
    need git-cliff
    need nix
    check_branch main
    check_clean
    check_up_to_date main
    if git rev-parse --quiet --verify "refs/tags/$tag" >/dev/null; then
        die "tag $tag already exists"
    fi

    local current
    current="$(cat VERSION)"
    echo "release: $current -> $version"

    restore() {
        git checkout --quiet -- VERSION CHANGELOG.md
    }

    trap 'echo; git reset --quiet -- VERSION CHANGELOG.md; restore; exit 130' INT
    echo "$version" >VERSION
    git-cliff --tag "$tag" -o CHANGELOG.md ||
        {
            restore
            die "git-cliff failed"
        }
    insert_notes "$version" ||
        {
            restore
            die "no '## [$version]' section in CHANGELOG.md"
        }

    # The $tag section of CHANGELOG.md becomes the tag message and the GitLab
    # release notes: add the breaking changes or any explanation now.
    if [[ -t 0 ]]; then
        echo "release: CHANGELOG.md generated. Edit the $version section if"
        read -r -p "  needed, then press Enter to continue (Ctrl-C aborts) "
    fi

    echo "release: building and smoke-testing pesto (nix flake check)"
    # the flake only sees files known to git
    git add VERSION CHANGELOG.md
    if ! nix flake check -L; then
        git reset --quiet -- VERSION CHANGELOG.md
        restore
        die "nix flake check failed: nothing committed"
    fi

    trap - INT
    git commit --quiet -m "chore(release): $tag"
    {
        printf 'Pesto %s\n\n' "$version"
        utilities/release/release_notes.sh CHANGELOG.md
    } | git tag --annotate --cleanup=verbatim --file=- "$tag"

    cat <<EOT
release: $tag tagged (message: git tag -n99 $tag). Publish with:

  git push --atomic $REMOTE main $tag && git push $MIRROR main $tag

EOT
    if [[ "$version" == *-rc.* ]]; then
        cat <<EOT
dev keeps its version: fix what the candidate showed on dev, merge dev into
main, then run prepare again with the next candidate (or with ${version%%-*}).
EOT
    else
        cat <<EOT
then start the next version on dev:

  utilities/release/release.sh start-dev X.Y.Z
EOT
    fi
}

start_dev() {
    local version="$1"
    check_version "$version"
    check_branch dev
    check_clean

    git merge --no-edit main ||
        die "merge of main failed: resolve it, then run start-dev again"

    echo "$version-dev" >VERSION
    git add VERSION
    git commit --quiet -m "chore: start $version development"

    cat <<EOT
release: dev is now at $version-dev. Publish with:

  git push $REMOTE dev && git push $MIRROR dev
EOT
}

cd "$(git rev-parse --show-toplevel)"

[[ $# -eq 2 ]] || usage
case "$1" in
prepare) prepare "$2" ;;
start-dev) start_dev "$2" ;;
*) usage ;;
esac
