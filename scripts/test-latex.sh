#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p target
test_dir=$(mktemp -d "$PWD/target/latex-test.XXXXXX")
trap 'rm -rf "$test_dir"' EXIT
xcrun --sdk macosx clang -mmacosx-version-min=13.0 -fobjc-arc -Wall -Wextra \
    -Werror=unguarded-availability -Inative -framework AppKit -framework QuartzCore \
    -framework PDFKit -framework UniformTypeIdentifiers -larchive \
    native/texcompiler.m native/glass.m native/dialogs.m tests/latex.m -o "$test_dir/check"
"$test_dir/check" "$test_dir"
