#pragma once
#include "Onglet.h"
#include "markdown/MdVue.h"
#include "reglages/Lecture.h"
#include <QTimer>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

class BarreRecherche;
class QLabel;
class QSplitter;
class QStackedWidget;
class QToolButton;
class QTreeWidget;

// Un fichier markdown ouvert : ses outils, son sommaire et sa vue. Le fichier
// n'est jamais modifié ici ; « Modifier » l'ouvre dans l'éditeur habituel, et
// l'onglet suit ce qui y est enregistré.
class OngletMarkdown : public Onglet
{
    Q_OBJECT
public:
    // Le fichier n'est lu qu'à l'appel de charger().
    OngletMarkdown(const QString &chemin, const QStringList &coffre, QWidget *parent = nullptr);
    ~OngletMarkdown() override;

    void definirCoffre(const QStringList &dossiers) { m_coffre = dossiers; } // où chercher les fichiers visés
    MdVue *vue() const { return m_vue; }
    bool estCharge() const override { return m_charge; }
    void allerAncre(const QString &ancre); // « Titre » ou « ^id » ; attend le chargement si besoin

    void definirChemin(const QString &chemin) override;
    void charger() override;
    void recharger() override;
    void consulter() override;
    void prendreClavier() override { m_vue->setFocus(); }
    void enregistrerPosition() override;
    void masquerOutils(bool oui) override;
    void definirCote(bool actif, bool trait) override;
    int placeSommaire() const override;
    QString endroit() const override { return m_endroit; } // titre de la partie affichée
    void imiter(const Onglet &autre) override;
    QJsonObject etatCopie() const override;
    void restaurerCopie(const QJsonObject &etat) override;
    void precedent() override;
    void suivant() override;
    bool aPrecedent() const override { return !m_avant.isEmpty(); }
    bool aSuivant() const override { return !m_apres.isEmpty(); }
    void ouvrirRecherche() override;
    void montrerPassage(const QString &recherche, const QStringList &termes, int page) override;
    bool fermerRecherche() override;
    void resultat(bool avant) override;
    void basculerSommaire() override;
    bool aSommaire() const override;
    bool sommaireMontre() const override;
    bool aSelection() const override { return m_vue->textCursor().hasSelection(); }
    void toutSelectionner() override { m_vue->selectAll(); }
    void montrerProprietes() override;
    void zoomer(bool plus) override { m_vue->zoomer(plus); }
    void tailleReelle() override { m_vue->definirZoom(1); }
    void defiler(int dx, int dy) override { m_vue->defiler(dx, dy); }
    void bordDocument(bool debut) override { m_vue->bordDocument(debut); }

signals:
    void charge();
    void recharge();
    void modifier(); // ouvrir l'éditeur
    void adresseVisee(const QString &adresse);
    void fichiersVises(const QStringList &fichiers, const QString &ancre); // plusieurs : homonymes
    void probleme(const QString &texte);

protected:
    void changeEvent(QEvent *e) override;

private:
    enum Etat { Lu, Absent, Illisible, TropGrand };
    struct Version {
        Etat etat = Lu;
        std::shared_ptr<const Markdown::Document> document; // nul : inchangé
    };
    void construire();
    void lire(bool forcer, bool vide = false); // vide : admettre un fichier vide
    void recevoir(const Version &v, bool vide);
    void chercherImages();
    void suivreLien(const QString &lien, bool wiki);
    void copierLien(const QString &lien, bool wiki); // l'adresse, ou le chemin complet du fichier visé
    void demanderMenu(const QPoint &ecran, const QString &lien, bool wiki);
    void retenir();
    void majHistorique();
    void majFil();
    void majZoom();
    void message(const QString &texte);
    void suivreFichier(bool oui);
    void remplirSommaire();
    void suivreSommaire();
    PositionMd lecture() const;

    QStringList m_coffre;
    QString m_suivi; // fichier surveillé
    MdVue *m_vue;
    std::shared_ptr<const Markdown::Document> m_document;
    std::shared_ptr<std::atomic_bool> m_stop = std::make_shared<std::atomic_bool>(false);
    int m_lecture = 0, m_recherches = 0, m_images = 0; // numéros, pour écarter une réponse périmée
    Etat m_etat = Lu; // du fichier, par rapport à la version affichée
    bool m_demande = false, m_charge = false, m_avertir = false;
    std::optional<QString> m_ancre; // à rejoindre après le chargement
    std::function<void()> m_passage; // de même
    std::optional<PositionMd> m_reprise; // au chargement, au lieu de la dernière position retenue
    QString m_endroit;
    QVector<MdVue::Position> m_avant, m_apres;

    QToolButton *m_precedent, *m_suivant, *m_bSommaire, *m_bZoom;
    QLabel *m_fil, *m_message;
    BarreRecherche *m_recherche;
    QWidget *m_outils, *m_filet;
    QTreeWidget *m_sommaire;
    QSplitter *m_partage;
    QStackedWidget *m_pile;
    bool m_sommaireVoulu = true;
    int m_choisi = -1, m_hauteurChoisie = -1; // titre choisi dans le sommaire, tant qu'on ne défile pas
    QTimer m_enregistrer, m_suivreSommaire, m_delai, m_attente;
};
