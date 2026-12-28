#pragma once
#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>

// Liens d'un fichier markdown : ce qu'ils visent, et où se trouve ce fichier.
namespace Markdown {

struct Cible {
    enum Genre { Refuse, Web, Ici, Fichier };
    struct Essai { QString fichier, ancre; };
    Genre genre = Refuse;
    QString texte; // l'adresse, ou l'ancre dans ce même fichier
    // Un nom peut contenir un vrai « # » ou un vrai « % » : lectures possibles, dans l'ordre.
    QVector<Essai> essais;
};
Cible analyser(const QString &lien, bool wiki); // wiki : écrit [[…]], donc sans %20

int pageDe(const QString &ancre); // « page=12 » : 11 ; -1 : pas une page

struct Trouvaille {
    QStringList fichiers; // plusieurs : homonymes ; aucun : introuvable
    QString ancre;
};
// Cherche dans le dossier du markdown, puis dans ses dossiers parents jusqu'à
// celui du coffre, puis par nom dans tout le coffre. Lit le disque : à appeler
// hors du fil de l'interface. Rend une réponse par cible.
QVector<Trouvaille> trouver(const QVector<Cible> &cibles, const QString &origine, const QStringList &coffre, const std::atomic_bool &stop);
}
