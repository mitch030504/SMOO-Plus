#!/bin/sh
# Host tests: no game, no console toolchain. Needs clang++ or g++ with sanitizers.
set -e
cd "$(dirname "$0")/.."
OUT=$(mktemp -d); trap 'rm -rf "$OUT"' EXIT
${CXX:-clang++} -std=c++23 -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-sanitize=enum -w \
    -include climits -include cstdint -include cmath -DNNSDK=1 -DNON_MATCHING \
    -Itests/stub -Iinclude -isystem lib/OdysseyHeaders -isystem lib/OdysseyHeaders/sead \
    tests/packet_test.cpp -o "$OUT/packet_test"
"$OUT/packet_test"
