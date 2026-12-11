#!/bin/sh
set -eu

ROOT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD_DIR=$(mktemp -d)
trap 'rm -rf "$BUILD_DIR"' EXIT

"${CXX:-c++}" -std=c++17 -Wall -Wextra \
  -I "$ROOT_DIR/tests/stubs" \
  -I "$ROOT_DIR/components/lucci_air" \
  "$ROOT_DIR/tests/test_lucci_air_protocol.cpp" \
  "$ROOT_DIR/components/lucci_air/lucci_air_protocol.cpp" \
  -o "$BUILD_DIR/test_lucci_air_protocol"
"$BUILD_DIR/test_lucci_air_protocol"
