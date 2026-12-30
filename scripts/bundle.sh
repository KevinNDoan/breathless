#!/bin/sh
set -eu

cd "$(dirname "$0")/.."
project=$(pwd)
target=aarch64-apple-darwin
cargo build --locked --release --target "$target" --target-dir "$project/target" "$@"

# Build against an isolated staging tree. Never update or run tlmgr inside
# the signed application, and never substitute tools from the build Mac.
tex="$project/target/texlive"
offline=${CARGO_NET_OFFLINE:-false}
for option in "$@"; do
    case "$option" in --offline|--frozen) offline=true ;; esac
done
if [ ! -d "$tex" ]; then
    if [ "$offline" = true ]; then
        echo 'Offline build needs the TeX runtime. Run ./scripts/setup-tex.sh first.' >&2
        exit 1
    fi
    ./scripts/setup-tex.sh
fi
require_tex_package() {
    package=$1
    shift
    for path in "$@"; do
        if [ ! -s "$tex/texmf-dist/$path" ]; then
            if [ "$offline" = true ]; then
                echo "Missing fonts. Run ./scripts/add-tex-packages.sh $package before building offline." >&2
                exit 1
            fi
            ./scripts/add-tex-packages.sh "$package"
            break
        fi
    done
}
require_tex_package cm-super fonts/type1/public/cm-super/sfrm1000.pfb
require_tex_package helvetic fonts/tfm/adobe/helvetic/phvb.tfm \
    fonts/vf/adobe/helvetic/phvb.vf fonts/type1/urw/helvetic/uhvb8a.pfb

stage=$(mktemp -d "$project/target/bundle.XXXXXX")
trap 'rm -rf "$stage"' EXIT
xcrun --sdk macosx clang -fobjc-arc -framework AppKit -framework Foundation native/icon.m -o "$stage/draw-icon"
bundle="$stage/breathless.app"
resources="$bundle/Contents/Resources"
mkdir -p "$bundle/Contents/MacOS" "$resources"
"$stage/draw-icon" "$resources/breathless.icns"
install -m 644 native/breathless.svg "$resources/breathless.svg"
install -m 644 native/Info.plist "$bundle/Contents/Info.plist"
install -m 755 "$project/target/$target/release/breathless" "$bundle/Contents/MacOS/breathless"

# Kpathsea locates the package trees relative to the engine. Keep its layout
# and symlink names intact. Ship only the tools used by the app, excluding
# the installer, package manager and Biber's duplicate universal launcher.
runtime="$resources/texlive"
bin="$runtime/bin/universal-darwin"
mkdir -p "$bin"
(
    cd "$tex"
    cp -cR LICENSE.CTAN LICENSE.TL release-texlive.txt texmf.cnf texmfcnf.lua \
        texmf-config texmf-dist texmf-var "$runtime/"
    cd bin/universal-darwin
    cp -cR pdftex pdflatex luahbtex lualatex xetex xelatex xdvipdfmx kpsewhich \
        latexmk makeindex bibtex synctex breathless-biber "$bin/"
)
# The prepared Biber cache normally has private permissions. Its files are
# compiler resources and need to be readable when the app changes owners.
chmod -R a+rX "$bin/breathless-biber"
find "$runtime/texmf-var/web2c" -type f -name '*.log' -delete
for tool in pdflatex xelatex lualatex latexmk bibtex breathless-biber/thin/biber; do
    test -x "$bin/$tool" || { echo "Missing embedded tool: $tool" >&2; exit 1; }
done
for format in pdftex/pdflatex xetex/xelatex luahbtex/lualatex; do
    test -s "$runtime/texmf-var/web2c/$format.fmt" || { echo "Missing TeX format: $format" >&2; exit 1; }
done
# Without these outlines, TS1 bullets can fail at the very end of a page
# when pdfTeX attempts bitmap generation inside the read-only runtime.
for size in 0600 1000; do
    test -s "$runtime/texmf-dist/fonts/type1/public/cm-super/sfrm$size.pfb" &&
        grep -q "^tcrm$size .*sfrm$size.pfb" "$runtime/texmf-var/fonts/map/pdftex/updmap/pdftex.map" || {
        echo "Missing TeX font or map for tcrm$size. Repair the staged cm-super package." >&2
        exit 1
    }
done
grep -q '^phvb8r .*uhvb8a.pfb' "$runtime/texmf-var/fonts/map/pdftex/updmap/pdftex.map" || {
    echo 'Missing TeX font map for phvb8r. Repair the staged helvetic package.' >&2
    exit 1
}
codesign --force --sign - "$bundle"
codesign --verify --strict --deep "$bundle"

# Only replace a previous build once the complete new bundle is signed.
output="$project/target/breathless.app"
if [ -e "$output" ]; then mv "$output" "$stage/previous.app"; fi
if ! mv "$bundle" "$output"; then
    if [ -e "$stage/previous.app" ]; then mv "$stage/previous.app" "$output"; fi
    exit 1
fi
touch "$output"
printf '%s\n' "$output"
