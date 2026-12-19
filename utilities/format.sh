#!/usr/bin/env bash
# Format the C and C++ sources of lib/, cli/ and test/GTest/ with clang-format (.clang-format).
# The test inputs (test/regression/, test/workflow/) and the polyhedral/ dependencies are left
# alone.
#
# usage: utilities/format.sh           format the files in place
#        utilities/format.sh --check   change nothing; list the badly formatted files, exit 1 if any
#
# CLANG_FORMAT picks the clang-format binary (default: clang-format).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
clang_format="${CLANG_FORMAT:-clang-format}"

check=0
case "${1:-}" in
"") ;;
--check) check=1 ;;
*)
	echo "usage: $0 [--check]" >&2
	exit 2
	;;
esac

cd "$root"
# find, not git ls-files: the CI image has no .git.
mapfile -t files < <(find lib cli test/GTest -type f \
	\( -name '*.c' -o -name '*.h' -o -name '*.cpp' -o -name '*.hpp' \) | sort)

if [ "$check" -eq 0 ]; then
	"$clang_format" -i "${files[@]}"
	exit 0
fi

status=0
for file in "${files[@]}"; do
	if ! "$clang_format" --dry-run -Werror "$file" >/dev/null 2>&1; then
		echo "$file: not clang-formatted"
		status=1
	fi
done
exit $status
