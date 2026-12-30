#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p target
test_dir=$(mktemp -d "$PWD/target/scrivener-test.XXXXXX")
trap 'rm -rf "$test_dir"' EXIT
xcrun --sdk macosx clang -mmacosx-version-min=13.0 -fobjc-arc -Wall -Wextra -Werror -Inative \
    -framework AppKit -framework QuartzCore -framework UniformTypeIdentifiers -larchive -lz \
    native/scrivrtf.m native/scrivener.m native/editor.m native/equation.m native/format.m native/glass.m \
    native/dialogs.m native/texcompiler.m native/binder.m tests/scrivener.m -o "$test_dir/check"
BREATHLESS_DATA_DIR="$test_dir" "$test_dir/check" "$test_dir" "$@"
