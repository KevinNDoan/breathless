#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p target
test_dir=$(mktemp -d "$PWD/target/backups-test.XXXXXX")
trap 'rm -rf "$test_dir"' EXIT
xcrun --sdk macosx clang -mmacosx-version-min=13.0 -fobjc-arc -Wall -Wextra -Werror -Inative \
    -framework Foundation native/backups.m tests/backups.m -o "$test_dir/check"
BREATHLESS_DATA_DIR="$test_dir" "$test_dir/check" "$test_dir"
