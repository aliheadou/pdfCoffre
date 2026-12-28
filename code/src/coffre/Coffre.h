#pragma once
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>
#include <optional>

// Un coffre est une simple liste de chemins, gardée dans les réglages.
// Rien n'est jamais écrit dans les dossiers.
struct Coffre {
    enum Tri { NomCroissant, NomDecroissant, Recents, Anciens };
    QString id; // vide tant que le coffre n'est pas enregistré
    QString nom;
    QStringList dossiers;
    Tri tri = NomCroissant;
    bool toutAfficher = false;
    QDateTime ouvert;
};

namespace Coffres {
QVector<Coffre> lister(); // du plus récemment ouvert au plus ancien
std::optional<Coffre> trouver(const QString &id);
bool enregistrer(Coffre &coffre); // crée ou remplace ; donne un id au besoin
bool retirer(const QString &id);  // n'efface aucun fichier

// Noms à afficher : les dossiers homonymes sont distingués par leur chemin.
QStringList nomsDistincts(const QStringList &dossiers);
// Avertissements : dossiers contenus dans un autre dossier de la liste.
QStringList chevauchements(const QStringList &dossiers);
bool memeDossier(const QString &a, const QString &b);
}
