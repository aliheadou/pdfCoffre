#pragma once
#include "coffre/Coffre.h"
#include "coffre/Explorateur.h"
#include "coffre/Textes.h"
#include <QHash>
#include <QSet>
#include <QTimer>
#include <QWidget>
#include <functional>
#include <optional>

class QLabel;
class QLineEdit;
class QMenu;
class QStackedWidget;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

// Panneau de gauche : les dossiers du coffre, lus au moment où on les déplie,
// le filtre par nom de fichier, et la recherche dans les textes. Les dossiers dépliés suivent les changements
// du disque sans que rien d'autre ne bouge.
class Arborescence : public QWidget
{
    Q_OBJECT
public:
    explicit Arborescence(QWidget *parent = nullptr);
    ~Arborescence() override;

    void definirCoffre(const Coffre &coffre); // sans id : aucun coffre
    void designer(const QString &fichier);    // met en évidence le PDF affiché
    void reveler(const QString &fichier);     // déplie jusqu'à ce fichier et le montre
    enum Recherche { Noms, DansLesTextes };
    void saisirFiltre(Recherche ou);
    Recherche recherche() const { return m_ou; }
    bool effacerFiltre(); // faux s'il était déjà vide
    void toutReplier();
    QStringList deplies() const; // dossiers dépliés, à redonner à deplier()
    void deplier(const QStringList &dossiers);
    void renommer(const QString &nom); // du coffre
    void actualiser();            // relit le coffre, puis émet changements()
    void appliquerActualisation(); // montre le nouvel état
    QString cheminCourt(const QString &chemin) const; // à partir du dossier du coffre
    // Dit si un fichier peut être ouvert à côté de celui qu'on lit.
    void definirACote(std::function<bool(const QString &)> possible) { m_aCote = std::move(possible); }
    QToolButton *boutonCoffre() const { return m_bCoffre; }
    QTreeWidget *arbre() const { return m_arbre; }
    QTreeWidget *trouves() const { return m_trouves; }

signals:
    void fichierChoisi(const QString &chemin);
    void ouvrirACote(const QString &chemin); // voir definirACote()
    void passageChoisi(const QString &chemin, const QString &recherche, const Passage &passage, bool aCote);
    void relocaliser(const QString &dossier);
    void retirer(const QString &dossier);
    void montrer(const QString &dossier); // dans le gestionnaire de fichiers
    void affichageChange(Coffre::Tri tri, bool toutAfficher);
    void nouveauCoffre();
    void depliageChange();
    void changements(const Changements &changements);

private:
    class Element;
    static QString cle(const QString &racine, const QString &dossier) { return racine + QLatin1Char('\n') + dossier; }
    void relire();
    void demander(Element *dossier, bool enDirect = false);
    void recevoir(int numero, const QString &racine, const QString &dossier, const QVector<Entree> &entrees, Explorateur::Etat etat, const Releve &releve);
    void inserer(Element *dossier, const QVector<Element *> &nouveaux, bool reclasser);
    // Mise à jour en direct.
    static bool suivi(const Element *dossier); // son contenu est visible
    void surveiller();
    void changer(const QStringList &dossiers);
    void situer(const QString &racine, const Repere &ici, const Repere &ancetre);
    bool patienter(Element *dossier, const QString &chemin);
    void rappeler(Element *dossier);
    void oublier(Element *element);
    void activer(QTreeWidgetItem *item);
    void trier(Element *dossier);
    void filtrer();
    void montrerTrouves();
    void chercherDans(Recherche ou);
    void recevoirTextes(int numero, const ResultatsTextes &r);
    void montrerPassages();
    const Passage *passage(const QTreeWidgetItem *item) const; // nul : ce n'en est pas un
    void poursuivreRevelation(const QString &dossierComplet = {});
    void menuElement(QTreeWidget *arbre, const QPoint &p);
    bool avant(const Entree &a, const Entree &b) const;

    Coffre m_coffre;
    std::function<bool(const QString &)> m_aCote;
    Explorateur *m_explorateur;
    QHash<QString, Element *> m_dossiers; // par cle()
    QString m_designe;
    QString m_choisi;    // dernier résultat du filtre ouvert
    QString m_aReveler;  // en attente de la lecture des dossiers
    QSet<QString> m_aDeplier; // de même, par cle()

    QLineEdit *m_filtre;
    QToolButton *m_bTri, *m_bReplier, *m_bCoffre, *m_bActualiser;
    QStackedWidget *m_pile;
    QTreeWidget *m_arbre, *m_trouves;
    QLabel *m_bilan;
    QTimer m_frappe, m_surveillance;
    bool m_veille = false; // abonné au veilleur
    int m_numero = 0, m_ticket = 0;
    bool m_relire = true, m_fini = false;
    QVector<Entree> m_resultats;

    Textes *m_textes;
    Recherche m_ou = Noms;
    QToolButton *m_bNoms, *m_bTextes;
    QLabel *m_lecture; // des textes : où elle en est
    bool m_relireTextes = true;
    int m_repondu = 0; // numéro de la recherche dont m_passages montre les résultats
    ResultatsTextes m_passages;

    std::optional<Inventaire> m_connu; // état du coffre à l'ouverture ou à la dernière actualisation
    Inventaire m_nouveau;
    int m_inventaire = 0;
    bool m_actualisation = false; // demandée par l'utilisateur
};
