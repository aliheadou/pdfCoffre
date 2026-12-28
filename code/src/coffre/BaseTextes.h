#pragma once
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <functional>

struct sqlite3;

// Le texte des fichiers déjà lus et son index, dans ~/.config/pdfCoffre : une
// recherche n'ouvre aucun fichier du coffre. Un objet par fil d'exécution.
class BaseTextes
{
public:
    enum Etat { Lu, SansTexte, Protege, Illisible };
    struct Page {
        int numero = 0; // à partir de 0 ; d'un markdown : le rang du premier texte de la partie
        QString titre; // numéro imprimé, ou titre de la partie d'un markdown
        QString texte;
    };
    struct Fichier {
        qint64 id = 0;
        qint64 taille = -1, modifie = 0; // de la version lue
        Etat etat = Lu;
        int essais = 0; // lectures commencées sans être finies
        bool aLire(qint64 t, qint64 m) const { return t != taille || m != modifie || essais == 1; }
        bool ecarte() const { return etat != Lu && taille >= 0 && essais != 1; } // lu, mais sans texte à fouiller
    };

    BaseTextes();
    ~BaseTextes();
    Q_DISABLE_COPY_MOVE(BaseTextes)
    static QString chemin();
    bool ouverte() const { return m_base; }

    // Les fichiers sont désignés par leur vrai chemin, sans lien symbolique.
    QHash<QString, Fichier> fichiers();
    // Avant de lire : si un fichier abîmé arrête l'application, l'essai reste compté, et il n'y en aura que deux.
    void commencer(const QString &fichier, qint64 taille, qint64 modifie);
    bool aJour(const QString &fichier, qint64 taille, qint64 modifie); // déjà lue, cette version
    void renoncer(const QString &fichier);  // lecture interrompue, à reprendre
    bool enregistrer(const QString &fichier, qint64 taille, qint64 modifie, Etat etat, const QVector<Page> &pages);
    void retirer(const QVector<qint64> &fichiers);

    // Les pages qui contiennent tous les termes, dans l'ordre des fichiers puis
    // des pages. S'arrête si visiter() rend faux.
    void chercher(const QStringList &termes, const std::function<bool(qint64 fichier, int page)> &visiter);
    Page page(qint64 fichier, int numero);

    // Sans accents, majuscules ni ligatures. places : pour chaque lettre du résultat, sa place dans le texte.
    static QString simplifier(const QString &texte, QVector<int> *places = nullptr);
    // Les mots d'une recherche, simplifiés ; ceux qui sont entre guillemets forment un seul terme.
    static QStringList termes(const QString &recherche);
    // Où se trouve ce terme dans un texte simplifié : début et longueur. Il peut
    // finir au milieu d'un mot, mais pas y commencer.
    static QVector<std::pair<int, int>> trouver(const QString &simple, const QString &terme);

private:
    bool ouvrir();
    void executer(const char *sql);
    sqlite3 *m_base = nullptr;
};
