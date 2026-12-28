#pragma once
#include "coffre/BaseTextes.h"
#include "coffre/Explorateur.h"
#include <deque>
#include <memory>

// Un endroit trouvé : une page de PDF, ou une partie de markdown.
struct Passage {
    int page = 0;  // voir BaseTextes::Page
    QString titre;
    QString extrait;
    QVector<std::pair<int, int>> mots; // trouvés dans l'extrait : début et longueur
    QStringList termes; // à surligner dans le fichier ouvert
};
struct FichierTrouve {
    Entree fichier;
    int total = 0; // passages
    QVector<Passage> passages; // les premiers
};
struct ResultatsTextes {
    QVector<FichierTrouve> trouves; // les premiers, ceux qui ont le plus de passages d'abord
    int fichiers = 0, passages = 0; // en tout
    bool echec = false; // rien ne peut être gardé, donc fouillé
    QVector<std::pair<Entree, BaseTextes::Etat>> ecartes; // dont le texte n'a pas pu être lu
};
Q_DECLARE_METATYPE(ResultatsTextes)
Q_DECLARE_METATYPE(QVector<Passage>)

// Recherche dans le texte des PDF et des markdown d'un coffre. Chaque fichier
// est lu une fois, en arrière-plan, puis seulement s'il change ; les recherches
// se font dans ce qui a été gardé. Ne fait que lire les dossiers du coffre.
class Textes : public QThread
{
    Q_OBJECT
public:
    static constexpr int FICHIERS = 200, PREMIERS = 3, SUITE = 20; // montrés : fichiers, passages au départ, puis à chaque fois

    explicit Textes(QObject *parent = nullptr);
    ~Textes() override;

    void definirRacines(const QStringList &racines); // arrête ce qui est en cours
    // Lit ce qui est nouveau, puis répond, et de nouveau à mesure que des
    // fichiers sont lus. texte vide : lit seulement. relire : reparcourt les dossiers.
    void chercher(int numero, const QString &texte, bool relire);
    void demanderSuite(int numero, const QString &fichier, int debut); // passages à partir du rang « debut »

    static Passage composer(const BaseTextes::Page &page, const QStringList &termes);
    // Le texte d'un fichier, par page ou par partie. Rend l'état ; s'arrête si stop devient vrai.
    static BaseTextes::Etat lire(const QString &fichier, QVector<BaseTextes::Page> &pages, const std::atomic_bool &stop);

signals:
    void resultats(int numero, const ResultatsTextes &r);
    void suite(int numero, const QString &fichier, int debut, const QVector<Passage> &passages);
    void avancement(int lus, int total); // égaux : tout est lu

protected:
    void run() override;

private:
    struct Demande { int numero = 0; QString texte; bool relire = false; };
    struct Suite { int numero = 0; QString fichier; int debut = 0; };
    using Jeton = std::shared_ptr<std::atomic_bool>; // vrai : abandonner
    struct Fichier { Entree entree; QString reel; };

    void preparer(const QStringList &racines, const Jeton &jeton);
    void lireFichier(const Fichier &f, const Jeton &jeton, int serie);
    void repondre();
    void repondre(const Suite &s);

    QMutex m_verrou;
    QWaitCondition m_reveil;
    QStringList m_racines;
    Demande m_demande;
    std::deque<Suite> m_suites;
    bool m_nouvelle = false, m_change = false; // m_change : des fichiers ont été lus depuis la réponse
    std::atomic_bool m_fin{false}, m_urgent{false};
    int m_lus = 0, m_total = 0, m_serie = 0; // d'une même préparation
    QThreadPool m_lecteurs;
    Jeton m_jeton = std::make_shared<std::atomic_bool>(false);
    std::unique_ptr<BaseTextes> m_ecrivain; // partagé par les lecteurs, qui y écrivent tour à tour

    // Utilisés seulement dans run().
    std::unique_ptr<BaseTextes> m_base;
    QHash<QString, Fichier> m_fichiers; // par vrai chemin
    int m_numero = 0;
    QStringList m_termes;
    QHash<QString, std::pair<qint64, QVector<int>>> m_trouves; // par chemin : numéro dans la base, et pages
};
