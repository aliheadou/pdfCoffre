#pragma once
#include "Onglet.h"
#include "pdf/PdfTravail.h"
#include "pdf/PdfVue.h"
#include "reglages/Lecture.h"
#include <QTimer>
#include <QWidget>
#include <optional>

class ListeArbre;
class PanneauPdf;
class QAction;
class QJsonObject;
class QSplitter;

// Un PDF ouvert : son sommaire et une vue, ou deux côte à côte pour lire deux
// passages en même temps. Les commandes vont à la vue active, la dernière où
// l'utilisateur a cliqué.
class OngletPdf : public Onglet
{
    Q_OBJECT
public:
    // dest : destination explicite ; sinon, reprise à la dernière position lue.
    // Le fichier n'est lu qu'à l'appel de charger().
    OngletPdf(const QString &chemin, const std::optional<PdfDest> &dest, QWidget *parent = nullptr);
    ~OngletPdf() override;

    void definirChemin(const QString &chemin) override;
    PdfVue *vue() const;
    bool estCharge() const override;
    void charger() override;
    void recharger() override;
    void consulter() override; // le note comme récent
    void prendreClavier() override { vue()->setFocus(); }
    void allerADest(const PdfDest &d);          // attend le chargement si besoin
    void allerA(const PdfVue::Position &p);
    PdfVue::Position position() const;

    bool doubleVue() const { return m_panneaux.size() > 1; }
    void basculerDouble(); // en revenant à une seule vue, garde l'active
    void montrerEnFace(const PdfDest &d); // dans l'autre moitié, créée au besoin : la page affichée reste visible
    PdfVue *moitie(int i) const;
    int moitieActive() const;
    QJsonObject etatDouble() const; // pour « Reprendre » ; vide en vue simple
    void restaurerDouble(const QJsonObject &etat);
    void definirCote(bool actif, bool trait) override;
    int colonnes() const override { return int(m_panneaux.size()); }
    int placeSommaire() const override; // dans la moitié de gauche
    QString endroit() const override; // « p. 12 »
    void imiter(const Onglet &autre) override; // en vue simple, même s'il est scindé
    QJsonObject etatCopie() const override;
    void restaurerCopie(const QJsonObject &etat) override;

    // Historique des déplacements dans ce PDF.
    void retenir(); // garde la position actuelle avant un saut
    void precedent() override;
    void suivant() override;
    bool aPrecedent() const override;
    bool aSuivant() const override;
    void ouvrirRecherche() override;
    bool fermerRecherche() override;
    void resultat(bool avant) override;
    void montrerPassage(const QString &recherche, const QStringList &termes, int page) override;
    void masquerOutils(bool oui) override;
    void basculerSommaire() override;
    bool aSommaire() const override;
    bool sommaireMontre() const override;
    bool sommaireVoulu() const { return m_sommaireVoulu; }
    void definirSommaireVoulu(bool oui); // même avant d'être lu
    bool aSelection() const override { return vue()->aSelection(); }
    void toutSelectionner() override { vue()->toutSelectionner(); }
    void montrerProprietes() override;
    QString motDePasse() const; // qui a ouvert ce PDF
    void zoomer(bool plus) override { vue()->zoomer(plus); }
    void tailleReelle() override { vue()->definirZoom(1); }
    void defiler(int dx, int dy) override { vue()->defiler(dx, dy); }
    void bordDocument(bool debut) override { vue()->bordDocument(debut); }
    void saisirPage();
    void enregistrerPosition() override;
    // Page (à partir de 0) pour un numéro imprimé ou une position ; -1 si aucune.
    static int trouverPage(const QString &saisie, const QStringList &etiquettes);

signals:
    void lienActive(const PdfLien &lien);
    void lienDansOnglet(const PdfDest &dest); // à ouvrir dans un autre onglet
    void charge();

protected:
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override;

private:
    PanneauPdf *ajouterPanneau();
    void demanderMenu(const QPoint &ecran, const std::optional<PdfLien> &lien);
    ActionsLien actions(const PdfLien &lien);
    void suivreEnFace(const PdfLien &lien);
    void chargerAutre(PanneauPdf *lu);
    void activer(PanneauPdf *p);
    void presenter();
    void dedoubler(const PositionLecture &position);
    void fermerMoitie(PanneauPdf *p);
    void partager();
    int largeurGauche(double part) const; // de la moitié de gauche, sommaire compris, pour cette part des pages
    void montrerSommaire(bool oui);
    void remplirSommaire();
    void suivreSommaire(int page);
    void noterAvancement();

    QVector<PanneauPdf *> m_panneaux; // un ou deux, de gauche à droite
    PanneauPdf *m_actif = nullptr;
    QSplitter *m_partage;
    double m_part = 0.5; // des pages de gauche dans la largeur
    bool m_aPartager = false, m_outilsMasques = false, m_placeTrait = false;
    bool m_demande = false, m_ouvert = false;
    QTimer m_enregistrer;
    QString m_endroit, m_motDePasse; // en attendant d'être lu

    QAction *m_aSommaire;
    ListeArbre *m_sommaire; // un seul, dans la moitié de gauche
    int m_largeurSommaire = 289;
    bool m_sommaireVoulu = true;
};
