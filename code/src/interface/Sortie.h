#pragma once
#include <QString>
#include <QStringList>
#include <QVector>
#include <optional>

class QPrinter;

// Ce qui sort de l'application à la demande de l'utilisateur : une copie d'un
// fichier, ou son impression. Le fichier d'origine n'est que lu. Ces fonctions
// peuvent durer : les appeler hors du fil de l'interface.
namespace Sortie {
bool memeFichier(const QString &a, const QString &b); // même par un lien
// Vide : réussi ; sinon, la raison de l'échec. Une cible existante est remplacée
// seulement quand la copie est complète.
QString copier(const QString &source, const QString &cible);

struct Impression {
    QString chemin, motDePasse;
    QVector<int> pages;    // à partir de 0 ; vide : toutes
    QString cible;         // PDF à écrire ; vide : envoyer à l'imprimante
    QStringList arguments; // de la commande lp
};
// Un PDF n'est pas redessiné : ses pages sont confiées telles quelles à CUPS.
// pages : voir pagesChoisies().
Impression preparer(const QPrinter &choix, const QString &chemin, const QString &motDePasse, const QVector<int> &pages, int nbPages);
QString imprimer(const Impression &i); // même réponse que copier()
// Celles de la boîte « Imprimer », à partir de 0 ; vide : toutes ; nul : aucune n'existe.
std::optional<QVector<int>> pagesChoisies(const QPrinter &choix, int nbPages, int courante);
void retirerPages(QPrinter &choix); // l'application les choisit elle-même : CUPS ne doit plus le faire
}
