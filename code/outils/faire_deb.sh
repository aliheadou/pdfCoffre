#!/bin/bash
# Fabrique le paquet .deb et l'archive du code source dans « livraison », à la racine du projet.
# Tout se fait dans une copie temporaire ; les essais automatiques sont lancés sur le programme du paquet.
# Usage : code/outils/faire_deb.sh
set -e
racine="$(cd "$(dirname "$0")/../.." && pwd)"
version="$(dpkg-parsechangelog -l "$racine/code/debian/changelog" -S Version)"
grep -q "project(pdfCoffre VERSION $version " "$racine/code/CMakeLists.txt" || { echo "La version $version de debian/changelog n'est pas celle de CMakeLists.txt." >&2; exit 1; }
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/pdfcoffre-$version"
tar -C "$racine/code" --exclude=./build -cf - . | tar -C "$tmp/pdfcoffre-$version" -xf -
cp "$racine/LICENSE" "$tmp/pdfcoffre-$version/"
cd "$tmp/pdfcoffre-$version"
DEB_BUILD_OPTIONS="${DEB_BUILD_OPTIONS:-parallel=7 noautodbgsym}" dpkg-buildpackage -us -uc
mkdir -p "$racine/livraison"
cp "$tmp"/pdfcoffre_"$version"_*.deb "$tmp/pdfcoffre_$version.tar.xz" "$racine/livraison/"
ls -l "$racine/livraison"
