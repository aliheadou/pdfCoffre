#pragma once
#include "coffre/Veilleur.h"
#include <QHash>
#include <QMetaType>
#include <QMutex>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QThreadPool>
#include <QVector>
#include <QWaitCondition>
#include <atomic>
#include <deque>
#include <functional>
#include <memory>

class QFileInfo;

struct Entree {
    enum Genre { Dossier, Pdf, Markdown, Epub, Djvu, Autre };
    Genre genre = Autre;
    QString chemin;
    QString nom; // sans l'extension, sauf pour un dossier
    QString type; // « PDF », « MD »...
    qint64 modifie = 0, taille = 0;
    static Genre genreDe(const QString &suffixe);
    static Entree de(const QFileInfo &f);
};
Q_DECLARE_METATYPE(Entree)

// Réponse à « ce sous-dossier contient-il un document ? », et les dossiers à
// surveiller pour savoir quand elle change : le sous-dossier d'abord, puis ceux
// qui mènent au document trouvé, ou tous (dans une limite) s'il n'y en a pas.
struct Sonde {
    bool documents = false;
    QVector<Repere> reperes;
};
using Sondes = QHash<QString, Sonde>; // par chemin

struct Releve {
    Repere ici;
    Sondes sondes; // vide avec « tout »
};
Q_DECLARE_METATYPE(Releve)

// Documents d'un coffre à un moment donné.
struct Inventaire {
    struct Trace { qint64 taille = 0, modifie = 0; bool operator==(const Trace &) const = default; };
    QHash<QString, Trace> documents; // par chemin
    QStringList absents;             // dossiers du coffre introuvables
};
Q_DECLARE_METATYPE(Inventaire)

struct Changements {
    QStringList ajoutes, disparus, absents;
    QVector<std::pair<QString, QString>> deplaces; // ancien et nouveau chemin
    bool aucun() const { return ajoutes.isEmpty() && disparus.isEmpty() && absents.isEmpty() && deplaces.isEmpty(); }
    static Changements entre(const Inventaire &avant, const Inventaire &apres);
};

// Lit les dossiers en arrière-plan : contenu d'un dossier au moment où on le
// déplie (plusieurs à la fois, pour qu'un dossier énorme ne retarde pas les
// autres), et recherche de noms dans tout le coffre. Ne fait que lire.
class Explorateur : public QThread
{
    Q_OBJECT
public:
    enum Etat { Partiel, Complet, Introuvable, Illisible };
    Q_ENUM(Etat)

    explicit Explorateur(QObject *parent = nullptr);
    ~Explorateur() override;

    // numero : rendu avec le résultat, pour écarter une réponse périmée.
    // racine : dossier du coffre par lequel on est passé (détection des boucles).
    // Sans « tout », les dossiers sans document et les autres fichiers sont omis.
    // connues : réponses encore valables, pour ne pas parcourir ces sous-dossiers.
    void lister(int numero, const QString &racine, const QString &dossier, bool tout, const Sondes &connues = {});
    void situer(const QString &racine); // présente ou non, et où guetter son retour
    // relire : reparcourt les dossiers au lieu de réutiliser la liste précédente.
    void chercher(int numero, const QString &texte, const QStringList &racines, bool tout, bool relire);
    void inventorier(int numero, const QStringList &racines);
    void abandonner(); // oublie tout ce qui est en attente

    static QString normaliser(const QString &texte); // sans accents ni majuscules
    static QString nomSimple(const QString &nom);     // sans majuscules, accents écrits d'une seule façon
    // Tous les fichiers qui portent un de ces noms (en « nomSimple »), par nom.
    // Parcourt le disque : à appeler hors du fil de l'interface.
    static QHash<QString, QStringList> reperer(const QStringList &racines, const QSet<QString> &noms, const std::atomic_bool &stop);

    // Les documents de ces dossiers, chacun une seule fois. De même.
    static Inventaire documents(const QStringList &racines, const std::atomic_bool &stop);

signals:
    void contenu(int numero, const QString &racine, const QString &dossier, const QVector<Entree> &entrees, Explorateur::Etat etat, const Releve &releve);
    void situe(const QString &racine, const Repere &ici, const Repere &ancetre); // ancetre : le plus proche dossier existant au-dessus
    void inventaire(int numero, const Inventaire &inventaire);
    void resultats(int numero, const QVector<Entree> &nouveaux, bool fini);

protected:
    void run() override;

private:
    struct Liste { int numero = 0; QString racine, dossier; bool tout = false; Sondes connues; };
    using Jeton = std::shared_ptr<std::atomic_bool>; // vrai : abandonner
    struct Demande { int numero = 0; QString texte; QStringList racines; bool tout = false, relire = false; };
    struct Lieu { QString chemin, reel; };
    struct Index {
        QStringList racines;
        bool tout = false, commence = false;
        std::deque<Lieu> dossiers, liens; // liens symboliques en dernier : le vrai chemin l'emporte
        QSet<QString> dossiersVus, fichiersVus;
        QVector<std::pair<Entree, QString>> entrees; // avec le nom normalisé
        bool complet() const { return commence && dossiers.empty() && liens.empty(); }
    };
    void faireListe(const Liste &l, const std::atomic_bool &stop);
    // Visite chaque fichier une seule fois ; s'arrête si visiter() rend faux.
    static void parcourir(std::deque<Lieu> dossiers, QSet<QString> vus, const std::atomic_bool &stop,
                          const std::function<bool(const QFileInfo &, const QString &reel)> &visiter, QVector<Repere> *visites = nullptr);
    static Sonde sonder(const Lieu &depart, QSet<QString> vus, const std::atomic_bool &stop);
    void avancerIndex();

    QMutex m_verrou;
    QWaitCondition m_reveil;
    Demande m_demande;
    bool m_nouvelle = false;
    std::atomic_bool m_fin{false}, m_urgent{false};
    QThreadPool m_listes;
    Jeton m_jeton = std::make_shared<std::atomic_bool>(false);

    // Utilisés seulement dans run().
    Index m_index;
    int m_numero = 0;
    QStringList m_mots;
};
