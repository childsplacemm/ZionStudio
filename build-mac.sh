#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
if [[ "$(uname -s)" != "Darwin" ]]; then echo "This script builds the native macOS app; run it on your Mac."; exit 1; fi
if ! command -v cmake >/dev/null; then echo "Please install CMake (brew install cmake)."; exit 1; fi
if ! xcode-select -p >/dev/null 2>&1; then echo "Install Xcode command line tools first: xcode-select --install"; exit 1; fi
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 "$@"
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
APP="$(find build/ZionStudio_artefacts -name 'Zion Studio.app' -type d -print -quit)"
if [[ -z "$APP" ]]; then echo "Build completed but app bundle not found."; exit 1; fi
echo "App built: $APP"
open "$APP"
