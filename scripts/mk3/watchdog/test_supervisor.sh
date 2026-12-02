#!/usr/bin/env bash
set -euo pipefail

watchdog_source=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
watchdog_test_dir=$(mktemp -d)
trap 'rm -rf -- "$watchdog_test_dir"' EXIT

"${CC:-cc}" -std=c11 -Wall -Wextra -Werror "$watchdog_source/test_supervisor.c" \
    -o "$watchdog_test_dir/test_supervisor"
"$watchdog_test_dir/test_supervisor"
