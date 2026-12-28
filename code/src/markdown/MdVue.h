#pragma once
#include "DocumentMd.h"
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QTextBrowser>
#include <QTextFormat>
#include <memory>

class QPrinter;
class QTextTable;

// Affiche un fichier markdown, sans jamais le modifier. Tout est posé dans un
// QTextDocument plat, une ligne par bloc ; les fonds, puces, cases et chevrons
// sont dessinés autour du texte, qui reste propre à sélectionner et à copier.
class MdVue : public QTextBrowser
{
    Q_OBJECT
public:
    // Endroit du fichier en haut de la fenêtre, indépendant du zoom.
    struct Position {
        int feuille = 0;     // rang du texte, voir Markdown::Document
        double decalage = 0; // de la fenêtre sous le début de ce texte
        bool operator==(const Position &) const = default;
    };
    static constexpr double ZOOM = 1.1; // au départ ; 1 : la taille du texte de l'interface

    explicit MdVue(QWidget *parent = nullptr);

    // Une nouvelle version du même fichier garde la position et les appels dépliés.
    // Rend, pour chaque texte de l'ancienne, sa place dans la nouvelle.
    // appels : ceux à plier ou déplier, voir appels() ; pour la première version.
    QVector<int> definirDocument(const std::shared_ptr<const Markdown::Document> &document, const QJsonObject &appels = {});
    void definirImages(const QHash<QString, QImage> &images); // par nom, tel qu'écrit dans le fichier
    const Markdown::Document &contenu() const { return *m_contenu; }

    double zoom() const { return m_zoom; }
    void definirZoom(double zoom);
    void zoomer(bool plus) { definirZoom(m_zoom + (plus ? 0.1 : -0.1)); }

    Position position() const;
    Position positionDepuis(int feuille) const; // la même, repérée par un autre texte affiché
    bool estAffichee(int feuille) const { return m_places.value(feuille, -1) >= 0; } // pas repliée
    void allerA(const Position &p);
    void montrer(int feuille); // la déplie au besoin et la place en haut
    void defiler(int dx, int dy);
    void bordDocument(bool debut);
    int titreCourant() const; // feuille du titre où l'on se trouve ; -1 : avant le premier

    bool estReplie(int appel) const;
    void basculer(int appel);
    QJsonObject appels() const; // ceux que l'utilisateur a pliés ou dépliés

    // Dessine le fichier tel qu'il est plié, dans les couleurs claires. Les pages
    // sont coupées entre deux lignes, jamais dans une rangée de tableau, une image
    // ou une équation ; un titre reste avec sa suite. Ne garde que les pages de
    // pageRanges(), si elles sont précisées. Rend leur nombre ; -1 : échec.
    int imprimer(QPrinter &imprimante) const;

    void chercher(const QString &texte); // vide : arrête la recherche
    void chercherPassage(const QStringList &termes, int feuille); // montre le premier trouvé à partir de cette feuille
    void resultatSuivant(bool avant);
    int nbResultats() const { return int(m_resultats.size()); }
    int resultatCourant() const { return m_resultat + 1; } // à partir de 1

signals:
    void lienActive(const QString &cible, bool wiki);
    void menuDemande(const QPoint &ecran, const QString &cible, bool wiki); // clic droit ; cible vide : pas sur un lien
    void zoomChange();
    void deplace(); // défilement, ou nouvelle disposition
    void rechercheChangee();

protected:
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void changeEvent(QEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    QMimeData *createMimeDataFromSelection() const override;
    QVariant loadResource(int, const QUrl &) override { return {}; } // rien n'est chargé par Qt

private:
    struct Contexte { // d'un bloc : retraits, en unités
        double gauche = 0, droite = 0;
        bool citation = false;
    };
    struct Zone { // fond ou trait autour de plusieurs blocs
        Markdown::Noeud::Genre genre;
        QColor couleur;
        int appel = -1; // sa feuille
        double gauche = 0, droite = 0, haut = 0, bas = 0, ligne = 24;
        int premier = 0, dernier = 0; // positions du premier et du dernier bloc
        QTextTable *table = nullptr;  // ou : finit par ce tableau
    };
    struct Marque { // à gauche d'une ligne
        int bloc;
        double x;
        QString texte; // numéro ; vide : puce ou case
        Markdown::Noeud::Tache tache;
        int niveau;
    };
    struct Tableau {
        QTextTable *table;
        double gauche, droite;   // retraits du bloc qui le contient
        // De chaque colonne, en pixels : son plus long mot, une largeur qui ne coupe
        // pas les textes courts, et tout son texte.
        QVector<double> min, bon, max;
    };
    struct Resultat { int feuille, debut, longueur; };

    void appliquerAppels(const QJsonObject &appels);
    void reconstruire();
    void poser(const Markdown::Noeud &n, const Contexte &k);
    void poserListe(const Markdown::Noeud &n, const Contexte &k, int niveau);
    void poserTable(const Markdown::Noeud &n, const Contexte &k);
    void poserTexte(const Markdown::Noeud &n, const Contexte &k, double haut, double bas);
    double reglerLigne(QTextBlockFormat &b, const QTextCharFormat &f, double interligne, bool objets) const;
    double ecartObjets(const QVector<Markdown::Morceau> &texte, const QTextCharFormat &base) const;
    QTextCharFormat format(const Markdown::Morceau &m, const QTextCharFormat &base) const;
    std::pair<double, double> mesurer(const QVector<Markdown::Morceau> &texte, const QTextCharFormat &base) const;
    void ouvrirBloc(const Contexte &k, const QTextCharFormat &f, double haut, double bas, double interligne, bool objets = false);
    void ecrire(const QVector<Markdown::Morceau> &texte, const QTextCharFormat &base, bool enBloc = false); // enBloc : bloc de code
    void fermerZone(Zone z, qsizetype place);
    QTextCharFormat format(double taille, bool gras = false) const;
    void definirLisible(bool oui);
    void calculerColonne();
    void ajusterMarges(QTextDocument *d);
    void ajusterBarre();
    void finirMiseEnPage();
    void trouver(); // remplit m_resultats
    void surligner();

    QRectF rectangle(const QTextBlock &b) const;                      // dans le document
    QRectF ligne(const QTextBlock &b, int rang = 0) const;             // -1 : la dernière
    QRectF rectangle(const Zone &z) const;
    using Etendue = std::pair<int, int>; // positions du premier et du dernier bloc
    Etendue visibles() const; // à l'écran
    QVector<std::pair<double, double>> coupes(double hauteur) const; // haut et bas de chaque page imprimée
    int appelSous(const QPoint &p) const; // titre repliable sous la souris ; -1 : aucun
    int visible(int feuille) const;       // elle-même, ou l'appel replié qui la cache
    void dessinerFonds(QPainter &g, Etendue visibles) const;
    void dessinerMarques(QPainter &g, Etendue visibles) const;

    std::shared_ptr<const Markdown::Document> m_contenu;
    QHash<QString, QImage> m_images;
    QHash<int, bool> m_appels; // choix de l'utilisateur : vrai si replié
    double m_zoom = ZOOM;
    bool m_lisible = false; // texte dans une colonne, et non sur toute la largeur
    double m_page = 0;      // hauteur d'une page imprimée ; 0 : à l'écran
    double m_colonne = 0, m_place = 0, m_bord = 0, m_bordDroit = 0; // en pixels : texte, tableaux, marges autour du texte
    double m_unite = 1, m_point = 1; // d'une mesure de la mise en page : en pixels, en points

    // Rempli par reconstruire().
    QVector<int> m_places; // position de chaque feuille dans le texte ; -1 : repliée
    QVector<Zone> m_zones;
    QVector<Marque> m_marques;
    QVector<Tableau> m_tables;
    QVector<std::pair<QString, bool>> m_liens;
    QTextCursor m_curseur;
    QTextTable *m_derniereTable = nullptr;
    bool m_vierge = true, m_premier = true, m_pose = false;
    int m_largeur = -1; // pour laquelle les marges ont été réglées
    double m_fixe = 0, m_marge = 0; // espace dû avant le prochain bloc

    QString m_cherche;
    QVector<Resultat> m_resultats;
    int m_resultat = -1;
    QPoint m_clic;
    bool m_main = false; // curseur en forme de main
};
