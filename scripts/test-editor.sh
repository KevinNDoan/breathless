#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p target
test_dir=$(mktemp -d "$PWD/target/editor-test.XXXXXX")
trap 'rm -f "$test_dir/check"; rmdir "$test_dir"' EXIT
xcrun --sdk macosx clang -mmacosx-version-min=13.0 -fobjc-arc -Wall -Wextra \
    -Werror=unguarded-availability -Inative -framework AppKit -framework PDFKit -framework QuartzCore \
    -framework UniformTypeIdentifiers native/editor.m native/equation.m native/format.m native/glass.m native/dialogs.m native/texcompiler.m tests/editor.m -o "$test_dir/check"
"$test_dir/check"
