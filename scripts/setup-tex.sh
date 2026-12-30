#!/bin/sh
# Stage the official BasicTeX archive for packaging inside breathless.app. No installer
# scripts are run, and the system TeX configuration is left untouched.
# Optional first argument: an already downloaded BasicTeX.pkg. For a local
# repository set BREATHLESS_TEX_REPO to its absolute path. The default uses
# CTAN for the current TeX Live release. BREATHLESS_TEX_BASE_ONLY=1 installs
# just BasicTeX for development. Release bundles require the extra packages.
set -eu
cd "$(dirname "$0")/.."
mkdir -p target
install_dir="$PWD/target/texlive"
if [ -e "$install_dir" ]; then
    echo "A local TeX installation already exists in $install_dir." >&2
    exit 1
fi
staging=$(mktemp -d "$PWD/target/basictex.XXXXXX")
trap 'rm -rf "$staging"' EXIT
package="${1:-}"
if [ -z "$package" ]; then
    package="$staging/BasicTeX.pkg"
    curl --fail --location --show-error --proto '=https' --retry 3 \
        https://mirror.ctan.org/systems/mac/mactex/BasicTeX.pkg --output "$package"
fi
signature=$(LC_ALL=C pkgutil --check-signature "$package")
printf '%s\n' "$signature"
printf '%s\n' "$signature" | grep -Fq 'Developer ID Installer: Richard Koch (RBGCY5RJWM)' || {
    echo 'The package does not match the expected BasicTeX developer identity.' >&2
    exit 1
}
pkgutil --expand-full "$package" "$staging/unpacked"
tree=$(find "$staging/unpacked" -type d -name '20[0-9][0-9]basic' -print -quit)
if [ -z "$tree" ] || [ ! -x "$tree/bin/universal-darwin/pdflatex" ]; then
    echo 'The package does not contain the expected BasicTeX distribution.' >&2
    exit 1
fi
bin="$tree/bin/universal-darwin"
for format in pdftex/pdflatex xetex/xelatex luahbtex/lualatex; do
    test -s "$tree/texmf-var/web2c/$format.fmt" || {
        echo "Missing TeX format $format" >&2
        exit 1
    }
done
"$bin/pdflatex" --version
if [ "${BREATHLESS_TEX_BASE_ONLY:-0}" != 1 ]; then
    export HOME="$staging/home" TMPDIR="$staging/temp" PATH="$bin:/usr/bin:/bin:/usr/sbin:/sbin"
    mkdir -p "$HOME" "$TMPDIR"
    repository="${BREATHLESS_TEX_REPO:-https://mirror.ctan.org/systems/texlive/tlnet}"
    "$bin/tlmgr" --repository "$repository" update --self
    # Dependencies are resolved against this TeX Live installation only.
    # shellcheck disable=SC2046
    "$bin/tlmgr" --repository "$repository" install $(cat scripts/tex-packages.txt)
    # Have the official Biber launcher expand its native runtime once during
    # setup. The application can then keep the runtime read-only and avoid
    # developer tool invocations from a sandboxed document.
    cache="$bin/breathless-biber"
    mkdir -m 700 "$cache"
    PAR_GLOBAL_TEMP="$cache" "$bin/biber" --version
    if [ ! -x "$cache/thin/biber" ]; then
        echo 'The native Biber runtime could not be prepared.' >&2
        exit 1
    fi
fi
mv "$tree" "$install_dir"
printf 'Staged TeX Live in %s for the next app build.\n' "$install_dir"
