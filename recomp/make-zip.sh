#!/bin/sh
# make-zip.sh: after `make release_build release_build141`, packs what the PC recomp installs into package/,
# one zip for each game version
set -e
cd "$(dirname "$0")/.."
VERSION=$(sed -n 's/^BUILDVER ?= //p' Makefile)
mkdir -p package

pack() {  # <game version> <build folder> [<romfs files of its own>]
    GAME=$(echo "$1" | tr -d .)
    NAME=SMOO-Plus-recomp-game$GAME
    DIR=package/$NAME
    rm -rf "$DIR"; mkdir -p "$DIR/exefs"
    cp "$2/SMOO-Plus-Speedrun.nso" "$DIR/exefs/subsdk4"
    cp "$2/main.npdm" "$DIR/exefs/"
    cp -r romfs LICENSE "$DIR/"
    [ -z "$3" ] || cp -r "$3/." "$DIR/romfs/"
    SHA=$(sha256sum "$DIR/exefs/subsdk4" | cut -d' ' -f1)
    sed "s/@VERSION@/$VERSION/; s/@GAME@/$1/; s/@FOLDER@/$NAME/; s/@COMMIT@/$(git rev-parse HEAD)/; s/@SHA256@/$SHA/" recomp/README.txt > "$DIR/README.txt"
    ZIP=SMOO-Plus-$VERSION-game$GAME.zip
    (cd package && rm -f "$ZIP" && zip -qrX "$ZIP" "$NAME" && sha256sum "$ZIP" && wc -c < "$ZIP")
    echo "game $1: subsdk4 $SHA"
}

pack 1.0.0 build
pack 1.4.1 build141 romfs141
