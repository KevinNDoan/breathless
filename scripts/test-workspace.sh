#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p target
test_dir=$(mktemp -d "$PWD/target/workspace-test.XXXXXX")
trap 'rm -f "$test_dir/check"; rmdir "$test_dir"' EXIT
xcrun --sdk macosx clang -mmacosx-version-min=13.0 -fobjc-arc -Wall -Wextra -Werror -Inative \
    -framework AppKit -framework LocalAuthentication -framework QuartzCore -framework PDFKit -framework ImageIO -framework UniformTypeIdentifiers -larchive -lz -framework AVFoundation -framework Vision -framework CoreMedia \
    native/discussion.m native/counts.m native/binder.m native/scrivener.m native/scrivrtf.m native/backups.m native/planning.m native/material.m native/inspector.m native/manuscript.m native/publish.m native/editor.m native/equation.m native/format.m native/glass.m native/dialogs.m native/history.m \
    native/shortcuts.m native/browser.m native/latex.m native/texcompiler.m tests/workspace.m -o "$test_dir/check"
"$test_dir/check"
