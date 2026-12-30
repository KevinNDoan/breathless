#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p target
test_dir=$(mktemp -d "$PWD/target/equation-test.XXXXXX")
trap 'rm -f "$test_dir/check"; rmdir "$test_dir"' EXIT
if [ -d "$PWD/target/texlive/bin/universal-darwin" ]; then
    export BREATHLESS_TEX_BIN="${BREATHLESS_TEX_BIN:-$PWD/target/texlive/bin/universal-darwin}"
fi
xcrun --sdk macosx clang -mmacosx-version-min=13.0 -fobjc-arc -Wall -Wextra -Werror -Inative \
    -framework AppKit -framework QuartzCore -framework PDFKit -framework UniformTypeIdentifiers \
    native/editor.m native/format.m native/glass.m native/dialogs.m native/texcompiler.m tests/equation.m -o "$test_dir/check"
"$test_dir/check"
