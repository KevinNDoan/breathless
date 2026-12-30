#!/bin/sh
# Install packages into the private TeX Live tree. Project builds never call
# this tool and never pass package names to a shell.
set -eu
cd "$(dirname "$0")/.."
bin="$PWD/target/texlive/bin/universal-darwin"
if [ ! -x "$bin/tlmgr" ]; then
    echo "Run ./scripts/setup-tex.sh first to create the local TeX distribution." >&2
    exit 1
fi
if [ "$#" = 0 ]; then
    echo "Usage: ./scripts/add-tex-packages.sh PACKAGE ...  (or --full)" >&2
    exit 2
fi
if [ "$#" = 1 ] && [ "$1" = "--full" ]; then
    set -- scheme-full
fi
for name in "$@"; do
    case "$name" in
        ''|-*|*[!A-Za-z0-9._+-]*)
            echo "Expected a TeX Live package name." >&2
            exit 2 ;;
    esac
done
scratch=$(mktemp -d "$PWD/target/tex-packages.XXXXXX")
trap 'rm -rf "$scratch"' EXIT
mkdir -p "$scratch/home" "$scratch/tmp"
export HOME="$scratch/home" TMPDIR="$scratch/tmp" PATH="$bin:/usr/bin:/bin:/usr/sbin:/sbin"
repo="${BREATHLESS_TEX_REPO:-https://mirror.ctan.org/systems/texlive/tlnet}"
"$bin/tlmgr" --repository "$repo" install "$@"
