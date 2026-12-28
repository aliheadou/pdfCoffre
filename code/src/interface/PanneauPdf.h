#pragma once
#include "pdf/PdfTravail.h"
#include "pdf/PdfVue.h"
#include "reglages/Lecture.h"
#include <QTimer>
#include <QWidget>
#include <functional>
#include <optional>

class BarreRecherche;
class QAction;
class QLabel;
class QLineEdit;
class QSplitter;
class QStackedWidget;
class QToolButton;

// Une vue d'un PDF : ses outils, sa recherche, son historique et ses pages.
// Un onglet en montre une, ou deux côte à côte. Chacune a son propre document,
// pour que l'une ne ralentisse pas l'autre.
class PanneauPdf : public QWidget
{
    Q_OBJECT
public:
    PanneauPdf(const QString &chemin, QAction *sommaire, QWidget *parent);
    ~PanneauPdf() override;

    void definirChemin(const QString &chemin);
    PdfVue *vue() const { return m_vue; }
    bool estCharge() const { return m_charge; }
    void charger(const QString &motDePasse = {}); // sans effet la seconde fois
    void recharger();
    QString motDePasse() const { return m_motDePasse; } // qui a ouvert ce PDF

    void appliquer(const PositionLecture &p, bool position);
    PositionLecture lecture() const;
    void allerADest(const PdfDest &d); // attend le chargement si besoin
    void allerA(const PdfVue::Position &p);
    PdfVue::Position position() const;
    void retenir();
    void precedent();
    void suivant();
    bool aPrecedent() const { return !m_avant.isEmpty(); }
    bool aSuivant() const { return !m_apres.isEmpty(); }
    void ouvrirRecherche();
    bool fermerRecherche();
    void resultat(bool avant);
    void montrerPassage(const QString &recherche, const QStringList &termes, int page); // de même
    void masquerOutils(bool oui);
    void saisirPage();
    void demanderProprietes(); // réponse par proprietes()

    void accueillirSommaire(QWidget *sommaire, int largeur); // à gauche des pages
    void elargirSommaire(int largeur);
    void presenter(bool premier, bool seul, bool actif, bool trait); // trait : sa place, même si elle est seule

signals:
    void choisi(); // clic ou clavier dans cette vue
    void sommaireElargi(); // à la souris
    void dedoubler();
    void fermer();
    void lienActive(const PdfLien &lien);
    void lienEnFace(const PdfLien &lien);
    void menuDemande(const QPoint &ecran, const std::optional<PdfLien> &lien);
    void charge();
    void recharge();
    void echec();
    void pageChangee(int page);
    void defile();
    void reglageChange();
    void proprietes(const PdfProprietes &p);

protected:
    bool eventFilter(QObject *o, QEvent *e) override;
    void changeEvent(QEvent *e) override;

private:
    void construire(QAction *sommaire);
    void majPage();
    void majLargeurPage();
    void majHistorique();
    void majZoom();
    void majFil();
    void message(const QString &texte);
    void demanderMotDePasse(bool dejaEssaye);
    void suivreFichier();

    QString m_chemin, m_motDePasse;
    QString m_suivi; // fichier surveillé
    PdfTravail *m_travail;
    PdfVue *m_vue = nullptr;
    PdfTravail::Etat m_etat = PdfTravail::Lu; // du fichier, par rapport à la version affichée
    bool m_charge = false, m_demande = false, m_avertir = false;
    int m_copie = -1; // d'un long texte : pour cent ; -1 : aucune
    std::optional<PdfDest> m_destEnAttente;
    std::optional<PdfVue::Position> m_posEnAttente;
    std::function<void()> m_passageEnAttente;
    QVector<PdfVue::Position> m_avant, m_apres;

    QToolButton *m_precedent = nullptr, *m_suivant = nullptr, *m_bSommaire = nullptr, *m_bZoom = nullptr, *m_bInverser = nullptr,
                *m_bDouble = nullptr, *m_bFermer = nullptr;
    QLineEdit *m_page = nullptr;
    QLabel *m_total = nullptr, *m_message = nullptr, *m_fil = nullptr;
    BarreRecherche *m_recherche = nullptr;
    QWidget *m_outils = nullptr, *m_trait = nullptr, *m_filet = nullptr;
    QSplitter *m_partage = nullptr;
    QStackedWidget *m_pile = nullptr;
    QTimer m_delai;
};
