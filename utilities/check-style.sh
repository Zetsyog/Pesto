#!/usr/bin/env bash
#
# Checks the code conventions of doc/conventions.md:
#   - clang-tidy (.clang-tidy) on the sources of lib/, cli/ and test/ in compile_commands.json,
#     and on the headers they include from those directories;
#   - every C++ header is a .hpp that starts with #pragma once;
#   - no header has a using-directive.
#
# usage: utilities/check-style.sh [build-dir] [-- extra run-clang-tidy arguments]
#
# The build directory must have been configured (CMAKE_EXPORT_COMPILE_COMMANDS is on) and built
# once, for the generated headers. Exit status: 0 when clean, 1 otherwise.

set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="${1:-$root/build}"
shift || true
[ "${1:-}" = "--" ] && shift

status=0

# Headers: .hpp, #pragma once, no using-directive.
cd "$root"
# find, not git ls-files: the CI image has no .git.
headers=$(find lib cli test/GTest -type f \( -name '*.h' -o -name '*.hpp' \) | sort)
for header in $headers; do
	case "$header" in
	*.hpp)
		if ! grep -qE '^#pragma once' "$header"; then
			echo "$header: missing #pragma once"
			status=1
		fi
		;;
	*.h)
		# C headers: callable from C, so no C++ in them.
		if grep -qE '^\s*(namespace|class|template)\b' "$header"; then
			echo "$header: C++ in a .h header (use .hpp)"
			status=1
		fi
		;;
	esac
	if grep -nE '^\s*using\s+namespace\b' "$header"; then
		echo "$header: using-directive in a header"
		status=1
	fi
done

# clang-tidy on the translation units of lib/, cli/ and test/GTest/.
if [ ! -f "$build/compile_commands.json" ]; then
	echo "$build/compile_commands.json not found: configure and build pesto first" >&2
	exit 1
fi
run_clang_tidy="${RUN_CLANG_TIDY:-run-clang-tidy}"
filter="^$root/(lib|cli|test/GTest)/"
if ! "$run_clang_tidy" -quiet -p "$build" -header-filter="$filter" \
	-extra-arg=-Wno-unknown-warning-option "$@" "$filter" >"$build/check-style.log" 2>&1; then
	grep -E '(warning|error):' "$build/check-style.log" | sort -u || cat "$build/check-style.log"
	status=1
fi

if [ $status -eq 0 ]; then
	echo "check-style: clean"
fi
exit $status
