#pragma once
#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>

// Position de lecture d'un PDF, commune à tous les coffres.
struct PositionLecture {
    int page = 0;
    double decalage = 0;             // fraction de la page au-dessus de la fenêtre
    QString mode = QStringLiteral("largeur"); // largeur, page, auto ou libre
    double zoom = 1;
    bool deuxPages = false, impaireGauche = false, continu = true;
    int rotation = 0; // quarts de tour, sens horaire
    QDateTime vu;     // dernière consultation ; vide : maintenant
    int pages = 0;    // du document ; 0 : inconnu
};

// Où l'on en est dans un fichier markdown.
struct PositionMd {
    int texte = 0;       // rang du texte en haut de la fenêtre, voir MdVue::Position
    double decalage = 0;
    QString debut;       // ses premiers mots : le retrouve si le fichier a changé
    double zoom = 0;     // 0 : celui de départ
    bool sommaire = true;
    QJsonObject appels;  // pliés ou dépliés, voir MdVue::appels()
    QDateTime vu;        // vide : maintenant
};

namespace Lecture {
bool lireMd(const QString &markdown, PositionMd &position);
void ecrireMd(const QString &markdown, const PositionMd &position); // même règle que ecrire()
QJsonObject versJson(const PositionLecture &position);
QJsonObject versJson(const PositionMd &position);
PositionLecture depuisJson(const QJsonObject &o);
PositionMd mdDepuisJson(const QJsonObject &o);
bool lire(const QString &pdf, PositionLecture &position);
// Sans effet si une lecture plus récente (vu) est déjà retenue : le même fichier
// peut être ouvert dans plusieurs onglets.
void ecrire(const QString &pdf, const PositionLecture &position);
// Les PDF lus depuis le dernier effacement, du plus récent au plus ancien ;
// certains peuvent ne plus exister.
QVector<std::pair<QString, QDateTime>> recents();
// Page lue (à partir de 0) et nombre de pages de tous les PDF, par vrai chemin.
QHash<QString, std::pair<int, int>> avancements();
// Vide la liste des PDF récents ; positions : oublie aussi où l'on en est dans
// chaque fichier.
void effacer(bool positions);
// Après le déplacement d'un dossier : reprend les positions sous le nouveau chemin.
void deplacer(const QString &ancienDossier, const QString &nouveauDossier);
}
