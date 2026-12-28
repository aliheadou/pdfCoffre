#pragma once
#include "PdfTypes.h"
#include <QAbstractScrollArea>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QTimer>
#include <optional>

class PdfTravail;

// Affichage continu des pages d'un PDF.
class PdfVue : public QAbstractScrollArea
{
    Q_OBJECT
public:
    enum Mode { Largeur, PageEntiere, Automatique, Libre };
    // Position : page (à partir de 0) et fraction de cette page déjà passée.
    struct Position { int page = 0; double decalage = 0; bool operator==(const Position &) const = default; };

    explicit PdfVue(PdfTravail *travail, QWidget *parent = nullptr);

    void definirDocument(const PdfInfos &infos);
    void remplacerDocument(const PdfInfos &infos); // nouvelle version : garde la position, le zoom et la recherche
    const PdfInfos &infos() const { return m_infos; }

    double zoom() const { return m_zoom; }
    Mode mode() const { return m_mode; }
    void definirZoom(double zoom);
    void definirMode(Mode mode);
    void zoomer(bool plus);

    bool deuxPages() const { return m_deux; }
    bool impaireGauche() const { return m_impaireGauche; }
    bool continu() const { return m_continu; }
    int rotation() const { return m_rotation; }
    void definirDeuxPages(bool oui);
    void definirImpaireGauche(bool oui); // sinon la première page est seule, à droite
    void definirContinu(bool oui);
    void definirRotation(int quarts);
    bool inverse() const { return m_inverse; }
    void definirInverse(bool oui); // pages en clair sur fond noir

    void changerPage(int rangees);  // de rangée en rangée (deux pages côte à côte)
    void bordDocument(bool debut);
    void defiler(int dx, int dy);   // en pixels ; change de page si l'affichage n'est pas continu

    int pageCourante() const;
    Position position() const;
    void allerA(const Position &p);
    void allerADest(const PdfDest &d);

    void chercher(const QString &texte);
    void resultatSuivant(bool avant);
    int nbResultats() const { return m_nbResultats; }
    int resultatCourant() const; // à partir de 1, 0 si aucun

    QString texteSelectionne() const;
    bool aSelection() const { return m_debut.page >= 0 && m_debut != m_bout; }
    void copier();

    qsizetype memoireImages() const;
    bool pageRendue(int page) const;
    QRect rectPage(int page) const; // dans la fenêtre visible

signals:
    void pageChangee(int page);
    void zoomChange();
    void lienActive(const PdfLien &lien);
    void menuDemande(const QPoint &ecran, const std::optional<PdfLien> &lien); // clic droit, sur ce lien
    void vaSauter(); // juste avant un déplacement à garder dans l'historique
    void rechercheChangee(bool finie);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void scrollContentsBy(int dx, int dy) override;
    void wheelEvent(QWheelEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;

private:
    // perime : fait avec une version précédente du fichier
    struct Rendu { QImage image; double echelle = 0; QRect zone; bool inverse = false; bool perime = false; };
    struct Repere { int page = -1; int mot = -1; int lettre = 0; // position entre deux lettres
        auto operator<=>(const Repere &) const = default; };

    struct Rangee { int premiere = 0, derniere = 0; double y = 0, hauteur = 0; };

    double echelle() const; // pixels logiques par point
    QSizeF taille(int page) const; // en points, rotation comprise
    double largeurColonne() const;
    int rangeeDe(int page) const;
    int rangeeA(int y) const; // y dans le contenu
    int pageSous(QPoint p) const;
    double centre() const;
    QRectF versEcran(int page, const QRectF &points) const;
    QPointF versPoints(int page, QPoint ecran) const;
    template<typename F> void changerVue(F &&f);
    bool pageTenue() const; // la page demandée est toujours celle affichée
    void placer(const Position &p, bool demandee);
    void disposer();
    void appliquerMode();
    double zoomDuMode(int largeur) const; // pour cette largeur de fenêtre
    bool deborde(double zoom) const;      // en hauteur : la barre de défilement servirait
    void changerZoom(double zoom, QPoint ancre);
    void demander();
    void nettoyer(int premiere, int derniere);
    void surveiller();
    const PdfLien *lienSous(QPoint p) const;
    Repere repereSous(QPoint p);
    void etendreSelection(QPoint p);
    void demanderMots(int page);
    void montrerResultat();
    QVector<QRectF> zonesSelection(int page) const;

    PdfTravail *m_travail;
    PdfInfos m_infos;
    Mode m_mode = Largeur;
    double m_zoom = 1;
    bool m_deux = false, m_impaireGauche = false, m_continu = true;
    int m_rotation = 0;
    bool m_inverse = false;
    QVector<Rangee> m_rangees;
    int m_rangee = 0;               // rangée affichée, si l'affichage n'est pas continu
    QVector<double> m_hauts, m_gauches; // m_gauches : par rapport au centre
    int m_visee = -1, m_valeurVisee = -1; // dernière page demandée
    double m_decalageVise = 0;
    bool m_demandee = false; // sinon, simple remise en place après un changement de taille
    double m_largeur = 0, m_hauteur = 0;
    bool m_disposition = false;
    int m_derniere = -1;

    QHash<int, Rendu> m_rendus;
    QHash<int, QVector<PdfLien>> m_liens;
    QSet<int> m_liensDemandes;
    QHash<int, QVector<PdfMot>> m_mots;
    QSet<int> m_motsDemandes;

    QPoint m_appui;
    bool m_glisse = false, m_bouton = false;
    Repere m_debut, m_bout;
    bool m_copieEnAttente = false;
    QTimer m_defilement;

    int m_numero = 0;
    QMap<int, QVector<QRectF>> m_resultats;
    int m_nbResultats = 0;
    int m_resPage = -1, m_resIndice = -1;
    bool m_attendPremier = false, m_finie = true;
    int m_departRecherche = 0;
    QString m_cherche;
    int m_ancienPage = -1, m_ancienIndice = 0; // résultat à retrouver après un rechargement

    // Position voulue quand une nouvelle version, plus courte, ne la contient plus.
    std::optional<Position> m_perdue;
    Position m_faute; // celle prise à la place
};
