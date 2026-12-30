#!/bin/sh
set -eu
cd "$(dirname "$0")/.."

cargo test --locked
./scripts/test-editor.sh
./scripts/test-rulers.sh
./scripts/test-workspace.sh
./scripts/test-browser.sh
./scripts/test-library-bridge.sh
./scripts/test-publish.sh
./scripts/test-equation.sh
