#pragma once
#include "Arborescence.h"
#include "OngletMarkdown.h"
#include "OngletPdf.h"
#include "coffre/Coffre.h"
#include "coffre/Explorateur.h"
#include <QMainWindow>
#include <QKeySequence>
#include <QPointer>
#include <QTimer>
#include <QVector>
#include <array>
#include <functional>

class Accueil;
struct EtatFenetre;
class QAction;
class QDialog;
class QMenu;
class QPrinter;
class QSplitter;
class QStackedWidget;
class Bande;
class Onglets;
class QToolButton;

class Fenetre : public QMainWindow
{
    Q_OBJECT
public:
    explicit Fenetre(QWidget *parent = nullptr);
    ~Fenetre() override;

    // --- Accueil : affiché tant que la fenêtre n'a ni coffre ni PDF ---
    static Fenetre *montrerAccueil(); // une seule fenêtre d'accueil à la fois
    bool surAccueil() const;
    Accueil *accueil() const { return m_accueil; }
    void reprendre(); // rouvre la séance précédente
    static Fenetre *avecFichier(const QString &chemin); // nullptr si aucun onglet ne le montre
    static Fenetre *sansCoffre();                       // existante, ou nouvelle
    void mettreDevant();

    // --- Coffres : une fenêtre par coffre ---
    const Coffre &coffre() const { return m_coffre; } // sans id : aucun
    void definirCoffre(const Coffre &coffre);
    // Montre la fenêtre de ce coffre, ou l'ouvre ici si la fenêtre n'en a pas, avec
    // ses onglets et ses dossiers dépliés de la dernière fois ; aZero : sans eux.
    Fenetre *ouvrirCoffre(const Coffre &coffre, bool aZero = false);
    void nouveauCoffre();
    void modifierCoffre() { modifierCoffre(m_coffre.id); }
    void retirerCoffre() { retirerCoffre(m_coffre.id); }
    // Un coffre quelconque, ouvert ou non dans une fenêtre.
    void renommerCoffre(const QString &id);
    void modifierCoffre(const QString &id);
    void retirerCoffre(const QString &id);
    void relocaliserDossier(const QString &dossier);
    void retirerDossier(const QString &dossier);
    void montrerArborescence(bool oui);
    void annoncerChangements(const Changements &c); // après « Actualiser »
    Arborescence *arborescence() const { return m_arborescence; }

    // --- Fenêtre scindée : deux côtés, chacun avec ses onglets ---
    // Le côté actif est le dernier où l'on a cliqué : il reçoit les commandes et
    // les fichiers ouverts. Celui de droite peut être vide : il attend un fichier.
    bool enDeux() const { return m_enDeux; }
    // non : tous les onglets reviennent dans une seule barre ; oui : ceux qui
    // étaient à droite la fois précédente y retournent.
    void mettreEnDeux(bool oui);
    int coteActif() const { return m_onglets == m_cotes[1]; }
    Onglet *montre(int cote) const; // l'onglet affiché de ce côté ; nullptr s'il est vide
    // De l'autre côté, en coupant la fenêtre au besoin. modele : l'onglet, sur ce
    // fichier, au même endroit duquel l'ouvrir ; sinon le dernier lu.
    Onglet *ouvrirACote(const QString &chemin, const Onglet *modele = nullptr);

    // cote : celui où le montrer ; sinon celui qui attend un fichier, ou l'actif.
    // S'il y est déjà ouvert, son onglet est montré ; ouvert de l'autre côté
    // seulement, il l'est une seconde fois, au même endroit.
    OngletPdf *ouvrir(const QString &chemin, const std::optional<PdfDest> &dest = {}, Onglets *cote = nullptr);
    // ancre : titre ou ^id à montrer ; sans elle, reprise à la dernière position.
    OngletMarkdown *ouvrirMarkdown(const QString &chemin, const QString &ancre = {}, Onglets *cote = nullptr);
    Onglet *ouvrirFichier(const QString &chemin, Onglets *cote = nullptr); // l'un ou l'autre, selon son extension
    Onglet *retrouver(const QString &chemin); // montre l'onglet déjà ouvert, de n'importe quel côté ; sinon l'ouvre
    OngletPdf *courant() const; // le PDF affiché du côté actif ; nullptr si c'est un markdown
    Onglet *affiche() const;    // l'onglet affiché du côté actif, quel que soit son type
    int nbOnglets() const;      // des deux côtés
    void suivreLien(OngletPdf *origine, const PdfLien &lien);
    void ouvrirVoisin(OngletPdf *o, const PdfDest &dest);
    // Passe d'un PDF ouvert à l'autre, dans l'ordre où ils ont été consultés.
    void pdfPrecedent();
    void pdfSuivant();
    void basculerPleinEcran();
    void basculerMenu(); // la touche Alt

    // --- Le fichier affiché ---
    void enregistrerCopie();
    void imprimer();
    // Le dernier onglet fermé, à sa place et au même endroit du fichier.
    void rouvrirOnglet();
    void effacerHistorique();
    void prendreEnMain(); // la page d'aide

protected:
    void closeEvent(QCloseEvent *) override;
    void showEvent(QShowEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;
    // Séparés pour que les tests puissent les remplacer.
    virtual void prevenir(const QString &texte);
    virtual void ouvrirAdresse(const QString &adresse);
    virtual void ouvrirDehors(const QString &chemin, bool demander);
    virtual void ouvrirDjvu(const QString &chemin, int page); // page à partir de 0 ; -1 : aucune
    virtual QString choisirHomonyme(const QStringList &chemins); // vide : renoncer
    virtual QStringList demanderFichiers(const QString &dossier); // boîte « Ouvrir »
    virtual bool confirmer(const QString &texte, const QString &action); // action : texte du bouton
    virtual QString choisirDossier(const QString &titre, const QString &depart);
    virtual std::optional<Coffre> editerCoffre(const Coffre &coffre);
    virtual QString saisirNom(const QString &actuel); // vide : renoncer
    virtual QString demanderCopie(const QString &nom); // où l'enregistrer ; vide : renoncer
    virtual bool choisirImpression(QPrinter &imprimante, int pages); // pages : 0 si inconnu
    virtual std::optional<bool> demanderEffacement(); // vrai : les positions aussi ; nul : renoncer

private:
    struct Commande {
        QString menu, texte; // sans texte : séparation
        QVector<QKeySequence> touches = {};
        std::function<void()> action = {};
        std::function<bool()> possible = {}; // sinon grisée
        std::function<bool()> coche = {};    // état d'une option
        QVector<QKeySequence> variantes = {}; // actives, mais non affichées
        QVector<QKeySequence> deLaVue = {};   // affichées ; la vue les traite elle-même
        // Pour le menu du clic droit : place (dizaines : les groupes) et texte plus court.
        int place = -1;
        QString court = {};
    };
    QVector<Commande> commandes();
    void construireMenus();
    void menuFichier(Onglet *o, const QPoint &ecran, const ActionsLien &lien);
    QVector<QAction *> ajouterCoffres(QMenu *m); // la liste, le coffre actuel coché
    void choisirFichiers();
    void fermer(Onglet *o);
    void changerDePdf(QVector<Onglet *> &depuis, QVector<Onglet *> &vers);
    void majHistorique();
    void majTitre();
    void menuCoffres();
    void choisirFichier(const QString &chemin);
    void chercherDansLeCoffre(Arborescence::Recherche ou);
    void majCouverture(Onglet *o); // dans la barre d'onglets
    void disposer();
    void majPage();
    QVector<Onglet *> tous() const; // de gauche à droite
    Onglet *trouver(const QString &chemin, const Onglets *cote = nullptr) const; // de ce côté, ou des deux
    void majCopies(); // fichiers ouverts plusieurs fois
    void majTitreOnglet(Onglet *o);
    OngletPdf *nouveauPdf(const QString &chemin, const std::optional<PdfDest> &dest, Onglets *cote); // sans l'afficher
    OngletMarkdown *nouveauMarkdown(const QString &chemin, Onglets *cote);
    Onglet *nouvelOnglet(const QString &chemin, Onglets *cote); // l'un ou l'autre
    void ajouterOnglet(Onglet *o, Onglets *cote);
    // Les deux côtés.
    Onglets *nouveauCote(const QString &nom);
    Onglets *coteDe(const QWidget *w) const; // celui qui le contient ; nullptr si aucun
    Onglets *autreCote(const Onglets *cote) const { return m_cotes[cote == m_cotes[0]]; }
    Onglets *coteEnAttente() const;          // vide ; nullptr si aucun
    Onglets *coteDuLien(const Onglet *origine, const QString &cible) const;
    void poser(Onglet *o, Onglets *cote, int rang = -1); // -1 : en dernier
    void passer(Onglet *o, Onglets *cote, int rang = -1);
    void deplacer(Onglet *o, Onglets *cote, int rang); // glissé à la souris
    void couper(Onglet *o, int cote);                  // glissé sous la barre : l'onglet de ce côté, les autres en face
    void montrer(Onglet *o);
    void activer(Onglets *cote, bool clavier = true);
    void changer(bool clavier = true); // un autre onglet devient celui qu'on lit
    void chargerAffiches();
    void separer();
    void recoller();
    void retenirDivision(); // avant de recoller
    void retrouverDivision();
    void partager();
    int milieu() const; // largeur du côté gauche qui donne partout la même largeur aux pages
    void majCotes();
    void menuOnglet(Onglets *cote, const QPoint &p);
    void suivreFichiers(OngletMarkdown *origine, const QStringList &fichiers, const QString &ancre);
    EtatFenetre etat() const;
    QStringList restaurer(const EtatFenetre &e, const std::optional<Coffre> &coffre); // rend les fichiers introuvables
    void annoncerAbsents(const QStringList &fichiers);
    static QVector<Fenetre *> ouvertes();
    static Fenetre *avecCoffre(const QString &id);
    static Fenetre *nouvelle(const QSize &taille);

    Coffre m_coffre;
    QStackedWidget *m_pages;
    Accueil *m_accueil;
    Arborescence *m_arborescence;
    QSplitter *m_partage;
    QWidget *m_gauche;  // les icônes, puis l'arborescence
    Bande *m_icones;
    bool m_arbreVoulu = true;
    QSplitter *m_coupe; // entre les deux côtés
    std::array<Onglets *, 2> m_cotes; // de gauche à droite ; le second est caché si la fenêtre n'est pas scindée
    Onglets *m_onglets; // le côté actif
    bool m_enDeux = false;
    // La dernière fenêtre scindée, pour la retrouver : les onglets de droite, et
    // celui qui était affiché à gauche. Fermé puis rouvert, un fichier reprend sa place.
    struct Place {
        QPointer<Onglet> onglet; // nul s'il a été fermé
        QString chemin;
        QJsonObject etat; // celui qu'il avait en se fermant, voir Onglet::etatCopie()
        bool droite, affiche;
    };
    QVector<Place> m_division;
    struct Ferme {
        QString chemin;
        QJsonObject etat; // voir Onglet::etatCopie()
        bool droite;      // de quel côté
        int rang;         // dans sa barre
    };
    QVector<Ferme> m_fermes; // le dernier à la fin
    QPointer<QDialog> m_aide;
    bool m_range = false; // des onglets changent de côté : leurs signaux ne comptent pas
    QTimer m_etiquettes;  // titres et couvertures des onglets à mettre à jour
    QToolButton *m_bPrecedent, *m_bSuivant, *m_bACote;
    QVector<Onglet *> m_avant, m_apres; // seulement des onglets ouverts
    Onglet *m_actuel = nullptr;
    bool m_navigue = false, m_restaure = false, m_fermee = false;
    bool m_altSeule = false; // enfoncée, sans autre touche ni clic depuis
};
