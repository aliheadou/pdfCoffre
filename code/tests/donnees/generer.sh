#!/bin/bash
# Fabrique les PDF d'essai à partir des .tex (pdflatex et ghostscript).
set -e
cd "$(dirname "$0")"
sortie="$(pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cp ./*.tex "$tmp"
cd "$tmp"
for f in principal annexe; do
  for i in 1 2 3; do pdflatex -interaction=nonstopmode -halt-on-error $f.tex >$f.txt || { tail -30 $f.txt; exit 1; }; done
done
gs -q -dBATCH -dNOPAUSE -sDEVICE=pdfwrite -sOwnerPassword=maitre -sUserPassword=secret -sOutputFile=protege.pdf annexe.pdf
# PDF « optimisé pour le web » dont la longueur inscrite est invalide : lisible,
# mais Poppler s'en plaint à chaque page.
gs -q -dBATCH -dNOPAUSE -sDEVICE=pdfwrite -dFastWebView=true -sOutputFile=lineaire.pdf annexe.pdf >/dev/null 2>&1
LC_ALL=C sed -i -E '1,20s|/L [0-9]|/L -|' lineaire.pdf
cp principal.pdf protege.pdf lineaire.pdf "$sortie/"
cp annexe.pdf "$sortie/annexe été à 2.pdf"
