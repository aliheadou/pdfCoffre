<img src="code/icons/icone-lecteur-pdf.svg" alt="" width="96">

# pdfCoffre

Lecteur de PDF et de markdown pour Ubuntu, léger et organisé en coffres.

Un coffre réunit des dossiers quelconques du disque, sans rien y déplacer ni y écrire.

## Installer

Pour Ubuntu 24.04 (64 bits).

1. Télécharger [pdfcoffre_0.3.0_amd64.deb](https://github.com/aliheadou/pdfCoffre/releases/download/v0.3.0/pdfcoffre_0.3.0_amd64.deb), ou choisir une autre version dans les [Releases](https://github.com/aliheadou/pdfCoffre/releases).
2. Dans le dossier du téléchargement :

```
sudo apt install ./pdfcoffre_0.3.0_amd64.deb
```

pdfCoffre apparaît alors dans le menu des applications, et dans « Ouvrir avec » pour les PDF. Le lecteur de PDF par défaut ne change pas.

Pour le désinstaller : `sudo apt remove pdfcoffre`. Les réglages restent dans `~/.config/pdfCoffre`.

## Ce qu'il fait

- **Coffres** : arborescence mise à jour en direct, filtre par nom. Un coffre se rouvre avec ses onglets et ses pages.
- **Recherche dans tout le coffre** : dans le texte des PDF et des markdown, avec la page et un extrait de chaque passage. Les fichiers sont lus une fois en arrière-plan, puis seulement s'ils changent.
- **PDF** : sommaire, recherche, copie du texte, liens internes, liens web et liens vers un autre PDF. La dernière page lue est retrouvée.
- **Aperçu des liens** : la souris arrêtée sur un renvoi montre l'endroit visé ; un clic avec la molette l'ouvre à côté, dans le document scindé.
- **Rechargement** : un PDF recompilé par LaTeX est relu tout seul, à la même page.
- **Document scindé** : deux passages du même PDF, l'un à côté de l'autre.
- **Fenêtre scindée** : deux fichiers différents côte à côte, avec des onglets à glisser d'un côté à l'autre.
- **Markdown** : tableaux, encadrés repliables, équations LaTeX et liens d'Obsidian, comme `[[livre.pdf#page=12|texte]]`. Affichage seulement : « Modifier » ouvre l'éditeur habituel.
- **Impression** : d'un PDF ou d'un markdown, en entier ou quelques pages, sur papier ou dans un fichier PDF.
- **Mode sombre** : pour l'interface et, séparément, pour les pages des PDF.

Les fichiers EPUB et DjVu sont listés dans les coffres et s'ouvrent dans leur application habituelle.

## Raccourcis utiles

| Touche | Action |
| --- | --- |
| Ctrl+O | Ouvrir un PDF ou un markdown |
| Ctrl+F | Chercher |
| Ctrl+Maj+F / Ctrl+Alt+F | Chercher dans tout le coffre : noms de fichiers / textes |
| Ctrl+P / Ctrl+S | Imprimer / enregistrer une copie |
| Alt+Entrée | Propriétés du fichier |
| Ctrl+L | Aller à une page |
| W / F / A | Largeur de la page / page entière / zoom automatique |
| D | Page double : deux pages côte à côte |
| O | En page double : pages impaires à gauche |
| V | Document scindé |
| Maj+V | Fenêtre scindée |
| Ctrl+Maj+T | Rouvrir le dernier onglet fermé |
| Ctrl+I | Inverser la couleur des pages des PDF |
| F8 / F9 | Montrer ou cacher les dossiers / le sommaire |
| Alt+← / Alt+→ | Revenir en arrière / avancer dans le fichier |
| F1 | Prise en main |
| Alt | Montrer ou cacher la barre de menu, où sont tous les autres raccourcis |

## Compiler

```
sudo apt install g++ cmake pkg-config qt6-base-dev qt6-svg-dev libpoppler-qt6-dev libmd4c-dev libqpdf-dev libsqlite3-dev libxcb1-dev
cmake -S code -B code/build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build code/build -j$(nproc)
./code/build/pdfcoffre fichier.pdf
```

Lancer les essais automatiques : `ctest --test-dir code/build -j$(nproc) --output-on-failure`

Faire le paquet `.deb`, dans `livraison/` (demande aussi `debhelper`) : `code/outils/faire_deb.sh`

## Fait avec

C++20, [Qt 6](https://www.qt.io), [Poppler](https://poppler.freedesktop.org) pour les PDF, [qpdf](https://qpdf.org) pour en extraire des pages, [SQLite](https://www.sqlite.org) pour la recherche, [MD4C](https://github.com/mity/md4c) pour le markdown et [MicroTeX](https://github.com/NanoMichael/MicroTeX) pour les équations (version modifiée, voir `code/tiers/microtex`).

## Licence

pdfCoffre est distribué sous licence [GPL version 3](LICENSE). MicroTeX et ses polices gardent leurs propres licences, dans `code/tiers/microtex`.
