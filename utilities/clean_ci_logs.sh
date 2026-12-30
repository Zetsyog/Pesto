#!/usr/bin/env bash
# Erase the logs and artifacts of old GitLab CI jobs. expire_in does not apply to job logs, so they
# pile up. The jobs and pipelines stay listed with their status; tag (release) jobs are skipped.
#
# usage: utilities/clean_ci_logs.sh [--days <n>] [--yes]
#
#   --days <n>   erase the jobs finished more than <n> days ago (default: 30)
#   --yes        really erase, which cannot be undone; without it, only report
#
# Needs jq and glab, logged in with the Maintainer role.
set -euo pipefail

days=30
erase=false

log() { echo "[clean_ci_logs] $*" >&2; }
usage() { sed -n '2,/^set /{/^#/s/^# \{0,1\}//p}' "$0"; }

while [ $# -gt 0 ]; do
    case $1 in
    --days)
        days=${2:-}
        shift
        ;;
    --yes) erase=true ;;
    -h | --help)
        usage
        exit 0
        ;;
    *)
        usage >&2
        exit 2
        ;;
    esac
    shift || true
done
if ! [[ $days =~ ^[1-9][0-9]*$ ]]; then
    log "--days needs a positive number"
    exit 2
fi

cd "$(dirname "$0")/.." # glab finds the project from the git remote
cutoff=$(date -u -d "$days days ago" +%Y-%m-%d)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

log "listing the jobs"
glab api --paginate "projects/:id/jobs?per_page=100" >"$tmp/pages.json"
jq -s --arg cutoff "$cutoff" '
    add // [] | map(select(.finished_at != null and .finished_at[:10] < $cutoff
        and .erased_at == null and (.tag | not) and ((.artifacts // []) | length > 0)))
    ' "$tmp/pages.json" >"$tmp/jobs.json"

count=$(jq length "$tmp/jobs.json")
jq -r --arg cutoff "$cutoff" '
    def mib: (. / 1048576 * 10 | round) / 10;
    def size: [.[].artifacts[].size // 0] | add // 0;
    "\(length) jobs finished before \($cutoff), \(size | mib) MiB",
    (group_by(.name) | sort_by(-size)[] | "  \(.[0].name): \(length) jobs, \(size | mib) MiB")
    ' "$tmp/jobs.json"

if [ "$count" -eq 0 ]; then
    exit 0
fi
if ! $erase; then
    log "nothing erased; rerun with --yes to erase them"
    exit 0
fi

# erase_job <id>
erase_job() {
    if glab api -X POST "projects/:id/jobs/$1/erase" >/dev/null 2>"$tmp/$1.err"; then
        echo "$1" >>"$tmp/erased"
    else
        echo "[clean_ci_logs] job $1: $(tr '\n' ' ' <"$tmp/$1.err")" >&2
        return 1
    fi
}
export -f erase_job
export tmp

# Check on one job first, so that a missing permission gives one error and not hundreds
touch "$tmp/erased"
first=$(jq -r '.[0].id' "$tmp/jobs.json")
if ! erase_job "$first"; then
    log "the first job could not be erased, stopping"
    exit 1
fi
status=0
jq -r '.[1:][].id' "$tmp/jobs.json" |
    xargs -r -P 4 -I {} bash -c 'erase_job "$1"' _ {} || status=1
log "erased $(wc -l <"$tmp/erased") of $count jobs"
exit $status
