#pragma once
#include <QJsonObject>
#include <QString>
#include <QWidget>
#include <functional>

class QMenu;

// Ce que l'on peut faire d'un lien au clic droit ; une fonction vide : impossible.
struct ActionsLien {
    std::function<void()> suivre, copier;
    std::function<void()> enFace, dansOnglet; // seulement vers un autre endroit du même PDF
    void remplir(QMenu *menu, QObject *contexte) const;
};

// Un fichier ouvert dans une fenêtre : un PDF (OngletPdf) ou un markdown
// (OngletMarkdown). La fenêtre ne connaît que ce qu'ils ont en commun.
class Onglet : public QWidget
{
    Q_OBJECT
public:
    Onglet(const QString &chemin, QWidget *parent) : QWidget(parent), m_chemin(chemin) {}

    QString chemin() const { return m_chemin; }
    virtual void definirChemin(const QString &chemin) = 0; // le fichier a été déplacé
    virtual void charger() = 0;   // sans effet la seconde fois
    virtual bool estCharge() const = 0;
    virtual void recharger() = 0; // relit le fichier, même s'il paraît inchangé
    virtual void consulter() = 0; // l'utilisateur le regarde
    virtual void prendreClavier() = 0;
    virtual void enregistrerPosition() = 0;
    virtual void masquerOutils(bool oui) = 0; // plein écran
    // Dans une fenêtre scindée. actif : il est du côté actif ; sinon, il ne prend
    // pas le clavier de lui-même. trait : laisser en haut la place du trait orange
    // d'un document scindé, pour que les outils des deux côtés soient alignés.
    virtual void definirCote(bool actif, bool trait) = 0;
    static constexpr int HAUT_TRAIT = 3;
    // La place qu'il lui faut : ses pages côte à côte, et la largeur du sommaire.
    virtual int colonnes() const { return 1; }
    virtual int placeSommaire() const = 0;

    // Le même fichier peut être ouvert plusieurs fois, dans des onglets
    // indépendants. Celui qu'on a regardé en dernier fait foi : c'est lui que
    // montre un clic dans les dossiers, et sa position qui est retenue.
    qint64 lu() const { return m_lu; } // quand ; croît d'une lecture à la suivante, 0 : jamais
    bool copie() const { return m_copie; } // un autre onglet de la fenêtre montre ce fichier
    void definirCopie(bool oui) { m_copie = oui; }
    virtual QString endroit() const = 0; // pour les distinguer : page, ou titre de la partie affichée ; vide : inconnu
    virtual void imiter(const Onglet &autre) = 0; // s'ouvre au même endroit ; avant d'être lu
    virtual QJsonObject etatCopie() const = 0; // pour « Reprendre » : ce qui n'est pas commun à tous
    virtual void restaurerCopie(const QJsonObject &etat) = 0;

    // Historique des déplacements dans ce fichier.
    virtual void precedent() = 0;
    virtual void suivant() = 0;
    virtual bool aPrecedent() const = 0;
    virtual bool aSuivant() const = 0;

    virtual void ouvrirRecherche() = 0;
    virtual bool fermerRecherche() = 0; // faux si elle n'était pas ouverte
    virtual void resultat(bool avant) = 0;
    // Va à un endroit trouvé en cherchant dans tout le coffre, et y surligne les
    // termes ; attend d'être lu si besoin. page : voir Passage.
    virtual void montrerPassage(const QString &recherche, const QStringList &termes, int page) = 0;

    virtual void basculerSommaire() = 0;
    virtual bool aSommaire() const = 0;
    virtual bool sommaireMontre() const = 0;
    virtual bool aSelection() const = 0; // du texte à copier
    virtual void toutSelectionner() = 0;
    virtual void montrerProprietes() = 0;
    virtual void zoomer(bool plus) = 0;
    virtual void tailleReelle() = 0;
    virtual void defiler(int dx, int dy) = 0;
    virtual void bordDocument(bool debut) = 0;

    // « dossier / nom », et une remarque éventuelle, pour la barre du haut.
    static QString texteFil(const QString &chemin, const QString &remarque = {});

signals:
    void menuDemande(const QPoint &ecran, const ActionsLien &lien); // clic droit dans la vue ; sans « suivre » : pas sur un lien
    void etatChange(); // à retenir pour « Reprendre »
    void endroitChange();

protected:
    void noterLecture(); // l'utilisateur le regarde maintenant
    void reprendreLecture(qint64 quand); // d'une séance précédente
    bool enLecture() const { return m_coteActif && isVisibleTo(window()); } // et non caché par un autre onglet

    QString m_chemin;
    bool m_coteActif = true;

private:
    static qint64 s_dernier;
    qint64 m_lu = 0;
    bool m_copie = false;
};
