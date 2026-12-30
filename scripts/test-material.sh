#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p target
test_dir=$(mktemp -d "$PWD/target/material.XXXXXX")
trap 'rm -rf "$test_dir"' EXIT
xcrun --sdk macosx clang -mmacosx-version-min=13.0 -fobjc-arc -Wall -Wextra -Werror -Inative \
    -framework AppKit -framework QuartzCore -framework PDFKit -framework ImageIO -framework UniformTypeIdentifiers \
    -framework AVFoundation -framework Vision -framework CoreMedia native/binder.m native/material.m native/editor.m native/equation.m \
    native/format.m native/glass.m native/dialogs.m native/texcompiler.m tests/material.m -o "$test_dir/check"
"$test_dir/check" "$test_dir"
