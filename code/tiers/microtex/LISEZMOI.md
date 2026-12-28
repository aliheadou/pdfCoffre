# MicroTeX, pour pdfCoffre

Dessine les équations LaTeX des markdowns.
Source : <https://github.com/NanoMichael/MicroTeX>, version `0e3707f6dafebb121d98b53c64364d16fefe481d` du 6 août 2024.

## Licences

- Code : MIT, voir `LICENSE`.
- Polices : voir `fonts/licences/`.
  - `BaKoMa_License.txt` : `cm*`, `eu*`, `msam10`, `msbm10`. Origine : <http://www.ctan.org/tex-archive/fonts/cm/ps-type1/bakoma>.
  - `Knuth_License.txt` : les polices Computer Modern d'origine.
  - `License_for_dsrom.txt` : `dsrom10`.
  - `OFL.txt` : les polices Euler de l'American Mathematical Society.
  - Domaine public : `rsfs10` et `stmary10`.

## Ce qui a été retiré

- Les polices grecques et cyrilliques, sous licence GPL, et leurs tables. Les lettres grecques viennent des polices mathématiques, le cyrillique d'une police du système.
- Les autres plates-formes, les exemples, `tinyxml2` et la lecture des fichiers de réglages.
- Les commandes à effet durable, qui changeraient les équations suivantes : `\newcommand`, `\renewcommand`, `\newenvironment`, `\DeclareMathOperator`, `\definecolor`, `\magnification`, etc.
- Les commandes dont le code sort de la mémoire, ou inutiles ici : `\multicolumn`, `\multirow`, `\hdotsfor`, `\intertext`, `\longdiv`, `\cellcolor`, `\rowcolor`, `\columncolor`, `\roman`, `\resizebox`, `\includegraphics`, etc.

## Ce qui a été changé

- `src/qt/` : dessin avec Qt récrit. Les polices sont lues dans les ressources du programme, sans être ajoutées au système, et leur taille ne dépend pas de l'écran.
- Une commande inconnue, un argument, un indice ou un exposant manquant sont refusés, au lieu d'être peints en rouge ou acceptés en silence.
- `{,}` et `{=}` ne changent plus le symbole pour toutes les équations suivantes ; une petite matrice ne rapetisse plus la suite.
- Fautes de mémoire corrigées : recherche dans les tables des polices, `&` dans un groupe d'une matrice, colonnes `@{…}`, `\limits` en premier, caractère absent d'une police, `\genfrac` avec un style inconnu.
- Travail limité pour chaque équation : imbrications, colonnes, nombre de boîtes.
- Ajoutés : `\bm`, `\tag`, `\label`, `\notag`, `\nonumber`, `\coloneqq`, `\bra`, `\ket`, `\mspace`, `\mathbbm`, les environnements `dcases`, `rcases` et ceux qui finissent par `*`.
