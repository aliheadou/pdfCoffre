# Prise en main

pdfCoffre affiche des PDF et des fichiers markdown, rangés en **coffres**. Les fichiers ne sont jamais modifiés ni déplacés.

## Les coffres

Un coffre réunit des dossiers quelconques du disque, par exemple `Livres` et `Articles`.

- **En créer un** : menu « Coffre », « Nouveau coffre… », puis choisir ses dossiers.
- **Trouver un fichier** : `F8` montre ou cache les dossiers, `Ctrl+Maj+F` les filtre par nom.
- **Trouver un passage** : `Ctrl+Alt+F` cherche dans le texte de tous les PDF et markdown du coffre. Tous les mots doivent être sur la même page ; entre guillemets, ils doivent aussi se suivre. La première fois, les fichiers sont lus en arrière-plan. Un PDF numérisé, fait d'images, n'a pas de texte à fouiller.
- **Le retrouver** : un coffre se rouvre avec ses onglets, chacun à la dernière page lue.

Un fichier peut aussi s'ouvrir sans coffre, avec `Ctrl+O` ou en le glissant dans la fenêtre.

## Lire un PDF

- **Taille** : `W` pour la largeur de la page, `F` pour la page entière, `D` pour la page double, deux pages côte à côte.
- **Se déplacer** : `F9` montre le sommaire, `Ctrl+L` va à une page, `Ctrl+F` cherche un mot.
- **Un lien vers une autre page** : la souris arrêtée dessus en montre un aperçu. Un clic avec la molette l'ouvre à côté, et le clic droit propose aussi un nouvel onglet.
- **Après un lien** : `Alt+Gauche` revient à l'endroit d'où il a été suivi.
- **Le soir** : `Ctrl+I` inverse la couleur des pages ; le bouton « Apparence » assombrit l'interface.

## Lire deux passages à la fois

- **Document scindé** : `V` montre le même PDF deux fois, côte à côte.
- **Fenêtre scindée** : `Maj+V` place deux fichiers côte à côte, chacun avec ses onglets. Un onglet se glisse d'un côté à l'autre ; tiré vers le bas, il crée la division.
- **À parts égales** : la barre de division s'arrête au milieu quand elle passe tout près, et un double-clic l'y remet.

## Les fichiers markdown

Les liens d'Obsidian vers un autre fichier ou vers une page de PDF, comme `[[livre.pdf#page=12|page 12]]`, s'ouvrent d'un clic. L'affichage est en lecture seule : « Modifier » ouvre l'éditeur habituel, et la page suit ce qui y est enregistré.

> [!tip] Les raccourcis
> Ils sont tous écrits dans les menus, à droite de chaque commande. La touche `Alt` cache ou montre la barre de menu. Un clic droit dans un fichier propose les commandes les plus utiles.

Les réglages et les dernières pages lues sont gardés dans `~/.config/pdfCoffre`.
