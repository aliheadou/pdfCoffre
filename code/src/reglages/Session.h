#pragma once
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <optional>

// Ce que « Reprendre » doit retrouver d'une fenêtre. Les pages lues n'y sont
// pas : elles sont communes à tous les coffres (voir Lecture).
struct EtatFenetre {
    QString coffre;      // id ; vide pour des PDF ouverts sans coffre
    QStringList onglets; // chemins, dans l'ordre
    int actif = -1;
    QStringList deplies; // dossiers dépliés, voir Arborescence::deplies()
    QByteArray geometrie, partage;
    bool arborescence = true;
    QJsonObject doubles; // documents scindés : chemin, puis OngletPdf::etatDouble()
    QStringList sansSommaire; // PDF dont le sommaire est masqué
    QJsonObject copies; // fichiers ouverts plusieurs fois : rang de l'onglet, puis Onglet::etatCopie()
    // Fenêtre scindée : les premiers onglets sont à gauche, les autres à droite.
    int gauche = 0;    // leur nombre ; 0 : un seul côté
    int autre = -1;    // l'onglet affiché du côté où n'est pas « actif »
    double part = 0.5; // largeur du côté gauche
    QJsonArray division; // sinon : ce qu'elle était avant d'être annulée, voir Fenetre::Place
};

namespace Session {
QVector<EtatFenetre> lire(); // les fenêtres de la dernière séance
bool ecrire(const QVector<EtatFenetre> &fenetres); // retient aussi l'état de chacun de leurs coffres
// Dernier état connu d'un coffre, même s'il n'était pas ouvert à la dernière séance.
std::optional<EtatFenetre> coffre(const QString &id);
void oublier(const QString &coffre); // retiré de la liste
void oublierFenetres(); // celles de la dernière séance ; les coffres gardent leur état
}
