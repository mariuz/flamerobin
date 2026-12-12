#!/bin/bash
# Copies the ICU libraries into the macOS app, next to the Firebird client.
#
# The client loads ICU at run time (dlopen), so the tools that copy the linked
# libraries don't know about it. Without ICU the client returns GMT* as the
# name of every time zone.
#
# Usage: bundle-macos-icu.sh <directory of the ICU libraries> <Frameworks directory>
set -euo pipefail

SOURCE_DIR="$1"
TARGET_DIR="$2"

mkdir -p "$TARGET_DIR"
rm -f "$TARGET_DIR"/libicu*.dylib

# The client looks for the full version, for example libicuuc.79.1.dylib. Copy
# only this file, and no links: they would become copies in a ZIP file.
for name in data uc i18n; do
    found=0
    for file in "$SOURCE_DIR/libicu$name".[0-9]*.[0-9]*.dylib; do
        [ -f "$file" ] || continue
        cp -fL "$file" "$TARGET_DIR/"
        found=1
    done
    if [ "$found" -ne 1 ]; then
        echo "error: libicu$name.<version>.dylib not found in $SOURCE_DIR" >&2
        exit 1
    fi
done

# The libraries depend on each other by names like libicudata.79.dylib
for file in "$TARGET_DIR"/libicu*.dylib; do
    chmod u+w "$file"
    install_name_tool -id "@rpath/$(basename "$file")" "$file"
    otool -L "$file" | sed -nE 's/^[[:space:]]+([^ ]*libicu[^ ]*\.dylib) .*/\1/p' | while read -r old; do
        library="$(basename "$old" | cut -d. -f1)"
        new="@rpath/$(basename "$TARGET_DIR/$library".[0-9]*.[0-9]*.dylib)"
        if [ "$old" != "$new" ]; then
            install_name_tool -change "$old" "$new" "$file"
        fi
    done
    if ! otool -l "$file" | grep -q 'path @loader_path '; then
        install_name_tool -add_rpath "@loader_path" "$file"
    fi
    # the changes above make the signature invalid
    codesign --force --sign - "$file"
done

echo "ICU libraries in $TARGET_DIR:"
ls -l "$TARGET_DIR"/libicu*.dylib
