#!/usr/bin/env bash
set -euo pipefail

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
source_dir="$repo/components/mk3_progress/fsw/cfs"
test_dir=$(mktemp -d)
trap 'rm -rf "$test_dir"' EXIT

"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -I "$source_dir" \
    "$repo/scripts/mk3/test_progress.c" "$source_dir/mk3_progress.c" -o "$test_dir/test_progress"
"$test_dir/test_progress"
