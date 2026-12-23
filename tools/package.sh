#!/usr/bin/env bash
# tools/package.sh <name> [build folder]: what CI publishes, in dist/. The
# engine and its papers, nothing of the games.
set -euo pipefail

name=$1
build=${2:-build}
version=${GITHUB_REF_NAME:-local}
version=${version//\//-}
[[ "${GITHUB_REF:-}" == refs/tags/* ]] || version=$(git rev-parse --short HEAD)
package=icb-$version-$name

rm -rf "dist/$package"
mkdir -p dist
if [ "$name" = android ]; then
    cp platforms/android/build/icb.apk "dist/$package.apk"
    exit
fi
mkdir "dist/$package"
cp README.md LICENSE CHANGES.md "dist/$package/"
case $name in
    windows-*)
        cp "$build/icb.exe" "dist/$package/"
        (cd dist && zip -qr "$package.zip" "$package") ;;
    *)
        cp "$build/icb" "dist/$package/"
        if [ "$name" != "${name#linux}" ]; then strip "dist/$package/icb"; fi
        tar -C dist -czf "dist/$package.tar.gz" "$package" ;;
esac
rm -rf "dist/$package"
