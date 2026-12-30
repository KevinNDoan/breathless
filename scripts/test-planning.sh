#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p target
test_dir=$(mktemp -d "$PWD/target/planning-test.XXXXXX")
trap 'rm -f "$test_dir/check"; rmdir "$test_dir"' EXIT
xcrun --sdk macosx clang -mmacosx-version-min=13.0 -fobjc-arc -Wall -Wextra -Werror -Inative \
    -framework AppKit -framework QuartzCore native/binder.m native/counts.m native/glass.m native/dialogs.m \
    tests/planning.m -o "$test_dir/check"
"$test_dir/check"
