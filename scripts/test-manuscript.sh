#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p target
test_dir=$(mktemp -d "$PWD/target/manuscript-test.XXXXXX")
trap 'rm -rf "$test_dir"' EXIT
xcrun --sdk macosx clang -mmacosx-version-min=13.0 -fobjc-arc -Wall -Wextra -Werror -Inative \
    -framework AppKit -framework QuartzCore -framework PDFKit -framework ImageIO -framework UniformTypeIdentifiers \
    -framework AVFoundation -framework Vision -framework CoreMedia -larchive -lz \
    native/counts.m native/binder.m native/backups.m native/planning.m native/material.m native/inspector.m \
    native/publish.m native/editor.m native/equation.m native/format.m native/glass.m native/dialogs.m \
    native/texcompiler.m native/scrivrtf.m native/scrivener.m tests/manuscript.m -o "$test_dir/check"
BREATHLESS_DATA_DIR="$test_dir" "$test_dir/check" "$test_dir"
