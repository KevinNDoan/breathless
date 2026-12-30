#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p target
test_dir=$(mktemp -d "$PWD/target/tex-check.XXXXXX")
trap 'rm -rf "$test_dir"' EXIT
if [ "${1:-}" = --bundled ]; then
    # Exercise NSBundle lookup from a copied application with spaces in
    # its name, no adjacent runtime and no developer environment override.
    unset BREATHLESS_TEX_BIN
    export BREATHLESS_TEST_PACKAGES=1 BREATHLESS_TEST_BUNDLE=1
    app="$test_dir/Moved breathless.app"
    cp -cR target/breathless.app "$app"
    codesign --verify --strict --deep "$app"
elif [ -d "$PWD/target/texlive/bin/universal-darwin" ]; then
    export BREATHLESS_TEX_BIN="${BREATHLESS_TEX_BIN:-$PWD/target/texlive/bin/universal-darwin}"
    if [ -e "$BREATHLESS_TEX_BIN/../../texmf-dist/tex/latex/pgfplots/pgfplots.sty" ]; then
        export BREATHLESS_TEST_PACKAGES=1
    fi
fi
xcrun --sdk macosx clang -mmacosx-version-min=13.0 -fobjc-arc -Wall -Wextra -Werror \
    -Inative -framework Foundation -framework PDFKit native/texcompiler.m tests/texcompiler.m -o "$test_dir/check"
if [ "${1:-}" = --bundled ]; then
    # Replace only the executable in the temporary copy with the test host.
    # Its compiler, resources and bundle layout match the release app.
    install -m 755 "$test_dir/check" "$app/Contents/MacOS/breathless"
    "$app/Contents/MacOS/breathless"
else
    "$test_dir/check"
fi
