#!/bin/sh
# make-zip.sh: after `make release_build`, packs what the PC recomp installs into package/
set -e
cd "$(dirname "$0")/.."
VERSION=$(sed -n 's/^BUILDVER ?= //p' Makefile)
DIR=package/SMOO-Plus-recomp
rm -rf "$DIR"; mkdir -p "$DIR/exefs"
cp build/SMOO-Plus-Speedrun.nso "$DIR/exefs/subsdk4"
cp build/main.npdm "$DIR/exefs/"
cp -r romfs LICENSE "$DIR/"
SHA=$(sha256sum "$DIR/exefs/subsdk4" | cut -d' ' -f1)
sed "s/@VERSION@/$VERSION/; s/@COMMIT@/$(git rev-parse HEAD)/; s/@SHA256@/$SHA/" recomp/README.txt > "$DIR/README.txt"
ZIP=SMOO-Plus-$VERSION-game100.zip
(cd package && rm -f "$ZIP" && zip -qrX "$ZIP" SMOO-Plus-recomp && sha256sum "$ZIP" && wc -c < "$ZIP")
echo "subsdk4 $SHA"
