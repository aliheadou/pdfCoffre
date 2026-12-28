#include "Fenetre.h"
#include "Accueil.h"
#include "Aide.h"
#include "Arborescence.h"
#include "Bande.h"
#include "EditeurCoffre.h"
#include "EnFond.h"
#include "Fiches.h"
#include "Icones.h"
#include "Milieu.h"
#include "Onglets.h"
#include "Seance.h"
#include "Sortie.h"
#include "Style.h"
#include "Theme.h"
#include "markdown/LiensMd.h"
#include "pdf/Liens.h"
#include "pdf/Vignettes.h"
#include "reglages/Lecture.h"
#include "reglages/Session.h"
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QFileDialog>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QPrintDialog>
#include <QPrinter>
#include <QProcess>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QMimeData>
#include <QMenu>
#include <QMenuBar>
#include <QKeyEvent>
#include <QLineEdit>
#include <QWindow>
#include <QShortcut>
#include <QSplitter>
#include <QStandardPaths>
#include <QStackedWidget>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <algorithm>
#include <utility>
#include <poppler-link.h>

namespace {
QString vraiChemin(const QString &chemin) // sans lien symbolique, si le fichier existe
{
    const QFileInfo f(chemin);
    const QString c = f.canonicalFilePath();
    return c.isEmpty() ? QDir::cleanPath(f.absoluteFilePath()) : c;
}

constexpr int MAX_FERMES = 30; // onglets que l'on peut rouvrir
constexpr int LARGEUR_MIN = 250; // du panneau de gauche : la place de ses icônes

QString nomTouche(const QKeySequence &t)
{
    QString s = t.toString(QKeySequence::PortableText);
    for (const auto &[de, vers] : {std::pair{"Shift", "Maj"}, {"PgDown", "Page suivante"}, {"PgUp", "Page précédente"}, {"Left", "Gauche"},
                                   {"Right", "Droite"}, {"Home", "Début"}, {"End", "Fin"}, {"Esc", "Échap"}, {"Backspace", "Retour arrière"},
                                   {"Space", "Espace"}, {"Return", "Entrée"}})
        s.replace(QLatin1String(de), QString::fromUtf8(vers));
    return s;
}
}

Fenetre::Fenetre(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("pdfCoffre"));
    resize(1280, 860);
    setAcceptDrops(true);
    m_gauche = new QWidget(this);
    m_arborescence = new Arborescence(m_gauche);
    m_partage = new QSplitter(this);
    m_partage->addWidget(m_gauche);
    m_coupe = new QSplitter(m_partage);
    m_coupe->setChildrenCollapsible(false);
    new Milieu(m_coupe, [this] { return milieu(); });
    // Pas tout de suite : pendant qu'un onglet s'en va, les rangs de la barre ne
    // sont plus ceux des onglets.
    m_etiquettes.setSingleShot(true);
    m_etiquettes.setInterval(0);
    connect(&m_etiquettes, &QTimer::timeout, this, [this] {
        for (Onglet *o : tous()) {
            majTitreOnglet(o);
            majCouverture(o);
        }
    });
    m_cotes = {nouveauCote(QStringLiteral("gauche")), nouveauCote(QStringLiteral("droite"))};
    m_cotes[1]->hide();
    m_onglets = m_cotes[0];
    m_partage->setStretchFactor(1, 1);
    m_partage->setChildrenCollapsible(false);
    m_partage->setSizes({309, 970});
    m_gauche->setMinimumWidth(LARGEUR_MIN);
    m_accueil = new Accueil(this);
    m_pages = new QStackedWidget(this);
    m_pages->addWidget(m_accueil);
    m_pages->addWidget(m_partage);
    setCentralWidget(m_pages);
    connect(m_accueil, &Accueil::reprendre, this, &Fenetre::reprendre);
    connect(m_accueil, &Accueil::nouveauCoffre, this, &Fenetre::nouveauCoffre);
    connect(m_accueil, &Accueil::ouvrirPdf, this, &Fenetre::choisirFichiers);
    connect(m_accueil, &Accueil::coffreChoisi, this, [this](const QString &id) {
        if (const auto c = Coffres::trouver(id))
            ouvrirCoffre(*c);
    });
    connect(m_accueil, &Accueil::reprendreAZero, this, [this](const QString &id) {
        if (const auto c = Coffres::trouver(id))
            ouvrirCoffre(*c, true);
    });
    connect(m_accueil, &Accueil::pdfChoisi, this, [this](const QString &chemin) {
        if (Fenetre *f = avecFichier(chemin)) { // déjà ouvert dans une autre fenêtre
            f->ouvrir(chemin);
            f->mettreDevant();
            close();
        } else {
            ouvrir(chemin);
        }
    });
    connect(m_accueil, &Accueil::renommer, this, &Fenetre::renommerCoffre);
    connect(m_accueil, &Accueil::modifier, this, qOverload<const QString &>(&Fenetre::modifierCoffre));
    connect(m_accueil, &Accueil::retirer, this, qOverload<const QString &>(&Fenetre::retirerCoffre));
    connect(m_accueil, &Accueil::montrer, this, [this](const QString &dossier) { ouvrirDehors(dossier, false); });
    Seance::instance().definirFenetres([] {
        QVector<EtatFenetre> r;
        for (const Fenetre *f : ouvertes())
            if (!f->m_fermee && !f->surAccueil())
                r << f->etat();
        return r;
    });
    connect(m_arborescence, &Arborescence::depliageChange, this, [] { Seance::instance().noter(); });
    for (const auto *s : {m_partage, m_coupe})
        connect(s, &QSplitter::splitterMoved, this, [] { Seance::instance().noter(); });
    connect(m_arborescence, &Arborescence::fichierChoisi, this, &Fenetre::choisirFichier);
    connect(m_arborescence, &Arborescence::passageChoisi, this, [this](const QString &chemin, const QString &recherche, const Passage &p, bool aCote) {
        if (Onglet *o = aCote ? ouvrirACote(chemin) : ouvrirFichier(chemin)) {
            o->montrerPassage(recherche, p.termes, p.page);
            o->prendreClavier();
        }
    });
    connect(m_arborescence, &Arborescence::ouvrirACote, this, [this](const QString &chemin) { ouvrirACote(chemin); });
    m_arborescence->definirACote([this](const QString &) { return affiche() != nullptr; });
    connect(m_arborescence, &Arborescence::nouveauCoffre, this, &Fenetre::nouveauCoffre);
    connect(m_arborescence, &Arborescence::relocaliser, this, &Fenetre::relocaliserDossier);
    connect(m_arborescence, &Arborescence::retirer, this, &Fenetre::retirerDossier);
    connect(m_arborescence, &Arborescence::changements, this, &Fenetre::annoncerChangements);
    connect(m_arborescence, &Arborescence::montrer, this, [this](const QString &dossier) { ouvrirDehors(dossier, false); });
    connect(m_arborescence, &Arborescence::affichageChange, this, [this](Coffre::Tri tri, bool tout) {
        m_coffre.tri = tri;
        m_coffre.toutAfficher = tout;
        Coffres::enregistrer(m_coffre);
    });
    menuCoffres();

    // Icônes générales : en haut à gauche, ou à côté des onglets si
    // l'arborescence est masquée.
    m_icones = new Bande(&Couleurs::barre, m_gauche);
    m_icones->setFixedHeight(Style::HAUT_ONGLETS);
    auto *ligne = new QHBoxLayout(m_icones);
    ligne->setContentsMargins(8, 7, 8, 7);
    ligne->setSpacing(3);
    const auto bouton = [&](const QString &ic, const QString &aide) {
        auto *b = boutonOutil(ic, aide, m_icones);
        ligne->addWidget(b);
        return b;
    };
    auto *colonne = new QVBoxLayout(m_gauche);
    colonne->setContentsMargins(0, 0, 0, 0);
    colonne->setSpacing(0);
    colonne->addWidget(m_icones);
    colonne->addWidget(m_arborescence, 1);
    connect(bouton("accueil", tr("Accueil (Alt+Début)")), &QToolButton::clicked, this, &Fenetre::montrerAccueil);
    connect(bouton("panneau", tr("Montrer ou masquer les dossiers (F8)")), &QToolButton::clicked, this, [this] { montrerArborescence(!m_arbreVoulu); });
    connect(bouton("ouvrir", tr("Ouvrir un PDF ou un markdown (Ctrl+O)")), &QToolButton::clicked, this, &Fenetre::choisirFichiers);
    auto *apparence = bouton("apparence", tr("Apparence : interface claire ou sombre, pages inversées"));
    apparence->setMenu(Theme::menu(apparence));
    apparence->setPopupMode(QToolButton::InstantPopup);
    m_bACote = bouton("aCote", tr("Fenêtre scindée : lire un autre fichier à côté (Maj+V)"));
    m_bACote->setCheckable(true);
    connect(m_bACote, &QToolButton::clicked, this, &Fenetre::mettreEnDeux);
    ligne->addStretch(1);
    m_bPrecedent = bouton("pdfPrecedent", tr("Fichier consulté précédemment (Alt+Maj+Gauche)"));
    m_bSuivant = bouton("pdfSuivant", tr("Fichier consulté ensuite (Alt+Maj+Droite)"));
    connect(m_bPrecedent, &QToolButton::clicked, this, &Fenetre::pdfPrecedent);
    connect(m_bSuivant, &QToolButton::clicked, this, &Fenetre::pdfSuivant);
    majHistorique();
    connect(&Fiches::instance(), &Fiches::change, this, [this](const QString &pdf) {
        if (const auto l = tous(); pdf.isEmpty() || std::any_of(l.begin(), l.end(), [&](const Onglet *o) { return o->chemin() == pdf; }))
            m_etiquettes.start();
    });
    majCotes();
    majPage();

    construireMenus();
    connect(&Theme::instance(), &Theme::barreMenuChangee, this, &Fenetre::disposer);
    disposer();
}

Fenetre::~Fenetre()
{
    // Les onglets sont détruits l'un après l'autre : ce qu'ils annoncent alors ne compte plus.
    for (Onglet *o : tous())
        o->disconnect(this);
    for (Onglets *c : m_cotes)
        c->disconnect(this);
}

// --- Menus et raccourcis ---

// Seule liste des commandes : elle remplit les menus et crée les raccourcis.
// Ces derniers sont ceux d'Evince, plus les onglets.
QVector<Fenetre::Commande> Fenetre::commandes()
{
    // o : tout onglet ; p : seulement un PDF ; v : la vue d'un PDF.
    const auto o = [this](auto action) -> std::function<void()> {
        return [this, action] {
            if (auto *x = affiche())
                action(x);
        };
    };
    const auto p = [this](auto action) -> std::function<void()> {
        return [this, action] {
            if (auto *x = courant())
                action(x);
        };
    };
    const auto v = [p](auto action) { return p([action](OngletPdf *x) { action(x->vue()); }); };
    const auto defiler = [o](int dx, int dy) { return o([dx, dy](Onglet *x) { x->defiler(dx, dy); }); };
    // Comme si la touche était tapée dans le texte affiché.
    const auto touche = [this, o](Qt::Key k, Qt::KeyboardModifiers m = {}) {
        return o([this, k, m](Onglet *x) {
            x->prendreClavier();
            if (QWidget *w = focusWidget()) {
                QKeyEvent e(QEvent::KeyPress, k, m);
                QApplication::sendEvent(w, &e);
            }
        });
    };
    const auto voisin = [this](int sens) -> std::function<void()> {
        return [this, sens] {
            if (const int n = m_onglets->count())
                m_onglets->setCurrentIndex((m_onglets->currentIndex() + sens + n) % n);
        };
    };
    const auto unOnglet = [this] { return affiche() != nullptr; };
    const auto unPdf = [this] { return courant() != nullptr; };
    const auto lisible = [this] { return affiche() && affiche()->estCharge(); };
    const auto unCoffre = [this] { return !m_coffre.id.isEmpty(); };
    const auto plusieurs = [this] { return m_onglets->count() > 1; };
    const auto etat = [this](auto lire) -> std::function<bool()> { return [this, lire] { return courant() && lire(courant()->vue()); }; };
    using K = Qt::Key;
    constexpr auto CTRL = Qt::CTRL;
    constexpr auto MAJ = Qt::SHIFT;
    constexpr auto ALT = Qt::ALT;
    const QString fich = tr("&Fichier"), edit = tr("É&dition"), aff = tr("&Affichage"), depl = tr("Dép&lacement"), cof = tr("&Coffre"), ong = tr("&Onglets"),
                  aide = tr("A&ide");
    // Aussi dans le menu du clic droit.
    const auto auClicDroit = [](int place, const QString &court, Commande c) {
        c.place = place;
        c.court = court;
        return c;
    };
    return {
        {fich, tr("Ouvrir un PDF ou un markdown…"), {CTRL | K::Key_O}, [this] { choisirFichiers(); }},
        {fich, tr("Recharger ce fichier"), {CTRL | K::Key_R}, o([](Onglet *x) { x->recharger(); }), unOnglet},
        {fich, {}},
        {fich, tr("Enregistrer une copie…"), {CTRL | K::Key_S}, [this] { enregistrerCopie(); }, unOnglet},
        {fich, tr("Imprimer…"), {CTRL | K::Key_P}, [this] { imprimer(); }, lisible},
        {fich, tr("Propriétés"), {ALT | K::Key_Return}, o([](Onglet *x) { x->montrerProprietes(); }), unOnglet, {}, {ALT | K::Key_Enter}},
        {fich, {}},
        {fich, tr("Fermer l'onglet"), {CTRL | K::Key_W}, [this] { fermer(affiche()); }, unOnglet},
        {fich, tr("Rouvrir le dernier onglet fermé"), {CTRL | MAJ | K::Key_T}, [this] { rouvrirOnglet(); }, [this] { return !m_fermes.isEmpty(); }},
        {fich, {}},
        {fich, tr("Accueil"), {ALT | K::Key_Home}, [] { montrerAccueil(); }},
        {fich, tr("Effacer l'historique…"), {}, [this] { effacerHistorique(); }},
        {fich, tr("Quitter, en fermant toutes les fenêtres"), {CTRL | K::Key_Q}, [] { QApplication::closeAllWindows(); }},

        auClicDroit(0, tr("Copier"), {edit, tr("Copier le texte sélectionné"), {}, touche(K::Key_C, Qt::ControlModifier), [this] { return affiche() && affiche()->aSelection(); }, {}, {}, {CTRL | K::Key_C}}),
        {edit, tr("Tout sélectionner"), {CTRL | K::Key_A}, o([](Onglet *x) { x->toutSelectionner(); }), lisible},
        {edit, {}},
        auClicDroit(10, tr("Chercher"), {edit, tr("Chercher"), {CTRL | K::Key_F, K::Key_Slash}, o([](Onglet *x) { x->ouvrirRecherche(); }), unOnglet}),
        {edit, tr("Résultat suivant"), {CTRL | K::Key_G, K::Key_F3}, o([](Onglet *x) { x->resultat(true); }), unOnglet},
        {edit, tr("Résultat précédent"), {CTRL | MAJ | K::Key_G, MAJ | K::Key_F3}, o([](Onglet *x) { x->resultat(false); }), unOnglet},
        {edit, tr("Fermer la recherche ou le filtre, quitter le plein écran"), {K::Key_Escape}, [this] {
             auto *x = affiche();
             const auto *f = QApplication::focusWidget();
             if (f && m_arborescence->isAncestorOf(f) && m_arborescence->effacerFiltre())
                 return;
             if (!(x && x->fermerRecherche()) && isFullScreen())
                 basculerPleinEcran();
         }},

        auClicDroit(21, tr("Largeur de la page"), {aff, tr("Largeur de la page"), {K::Key_W}, v([](PdfVue *x) { x->definirMode(PdfVue::Largeur); }), unPdf, etat([](PdfVue *x) { return x->mode() == PdfVue::Largeur; })}),
        auClicDroit(22, tr("Page entière"), {aff, tr("Page entière"), {K::Key_F}, v([](PdfVue *x) { x->definirMode(PdfVue::PageEntiere); }), unPdf, etat([](PdfVue *x) { return x->mode() == PdfVue::PageEntiere; })}),
        {aff, tr("Zoom automatique"), {K::Key_A}, v([](PdfVue *x) { x->definirMode(PdfVue::Automatique); }), unPdf, etat([](PdfVue *x) { return x->mode() == PdfVue::Automatique; })},
        {aff, tr("Agrandir"), {K::Key_Plus, CTRL | K::Key_Plus}, o([](Onglet *x) { x->zoomer(true); }), unOnglet, {}, {K::Key_Equal, CTRL | K::Key_Equal}},
        {aff, tr("Réduire"), {K::Key_Minus, CTRL | K::Key_Minus}, o([](Onglet *x) { x->zoomer(false); }), unOnglet},
        {aff, tr("Taille réelle (100 %)"), {CTRL | K::Key_0}, o([](Onglet *x) { x->tailleReelle(); }), unOnglet},
        {aff, {}},
        auClicDroit(23, tr("Page double"), {aff, tr("Page double : deux pages côte à côte"), {K::Key_D}, v([](PdfVue *x) { x->definirDeuxPages(!x->deuxPages()); }), unPdf, etat([](PdfVue *x) { return x->deuxPages(); })}),
        auClicDroit(24, tr("Pages impaires à gauche"), {aff, tr("Pages impaires à gauche"), {K::Key_O}, v([](PdfVue *x) { x->definirImpaireGauche(!x->impaireGauche()); }), [this] { return courant() && courant()->vue()->deuxPages(); }, etat([](PdfVue *x) { return x->impaireGauche(); })}),
        {aff, tr("Défilement continu"), {K::Key_C}, v([](PdfVue *x) { x->definirContinu(!x->continu()); }), unPdf, etat([](PdfVue *x) { return x->continu(); })},
        {aff, tr("Tourner à gauche"), {CTRL | K::Key_Left}, v([](PdfVue *x) { x->definirRotation(x->rotation() - 1); }), unPdf},
        {aff, tr("Tourner à droite"), {CTRL | K::Key_Right}, v([](PdfVue *x) { x->definirRotation(x->rotation() + 1); }), unPdf},
        auClicDroit(20, tr("Document scindé"), {aff, tr("Document scindé : deux passages du même PDF"), {K::Key_V}, p([](OngletPdf *x) { x->basculerDouble(); }), unPdf, [this] { return courant() && courant()->doubleVue(); }}),
        {aff, tr("Fenêtre scindée : un autre fichier à côté"), {MAJ | K::Key_V}, [this] { mettreEnDeux(!m_enDeux); }, unOnglet, [this] { return m_enDeux; }},
        auClicDroit(25, tr("Inverser la couleur des pages"), {aff, tr("Inverser la couleur des pages des PDF (clair sur fond noir)"), {CTRL | K::Key_I}, [] {
             auto &t = Theme::instance();
             t.definirPagesInversees(!t.pagesInversees());
         }, {}, [] { return Theme::instance().pagesInversees(); }}),
        {aff, {}},
        auClicDroit(13, tr("Sommaire"), {aff, tr("Sommaire"), {K::Key_F9}, o([](Onglet *x) { x->basculerSommaire(); }), [this] { return affiche() && affiche()->aSommaire(); }, [this] { return affiche() && affiche()->sommaireMontre(); }}),
        {aff, tr("Dossiers du coffre"), {K::Key_F8}, [this] { montrerArborescence(!m_arbreVoulu); }, [this] { return !surAccueil(); }, [this] { return m_arbreVoulu; }},
        {aff, tr("Plein écran"), {K::Key_F11}, [this] { basculerPleinEcran(); }, {}, [this] { return isFullScreen(); }},

        {depl, tr("Page suivante"), {K::Key_N, CTRL | K::Key_PageDown}, v([](PdfVue *x) { x->changerPage(1); }), unPdf},
        {depl, tr("Page précédente"), {K::Key_P, CTRL | K::Key_PageUp}, v([](PdfVue *x) { x->changerPage(-1); }), unPdf},
        {depl, tr("Dix pages plus loin"), {MAJ | K::Key_PageDown}, v([](PdfVue *x) { x->changerPage(10); }), unPdf},
        {depl, tr("Dix pages plus haut"), {MAJ | K::Key_PageUp}, v([](PdfVue *x) { x->changerPage(-10); }), unPdf},
        {depl, tr("Première page"), {CTRL | K::Key_Home}, o([](Onglet *x) { x->bordDocument(true); }), unOnglet, {}, {}, {K::Key_Home}},
        {depl, tr("Dernière page"), {CTRL | K::Key_End}, o([](Onglet *x) { x->bordDocument(false); }), unOnglet, {}, {}, {K::Key_End}},
        {depl, tr("Aller à la page…"), {CTRL | K::Key_L}, p([](OngletPdf *x) { x->saisirPage(); }), unPdf},
        {depl, {}},
        auClicDroit(11, tr("Revenir en arrière"), {depl, tr("Revenir en arrière dans ce fichier"), {ALT | K::Key_Left, ALT | K::Key_P}, o([](Onglet *x) { x->precedent(); }), [this] { return affiche() && affiche()->aPrecedent(); }, {}, {K::Key_Back}}),
        auClicDroit(12, tr("Avancer"), {depl, tr("Avancer de nouveau dans ce fichier"), {ALT | K::Key_Right, ALT | K::Key_N}, o([](Onglet *x) { x->suivant(); }), [this] { return affiche() && affiche()->aSuivant(); }, {}, {K::Key_Forward}}),
        {depl, {}},
        {depl, tr("Écran suivant"), {}, touche(K::Key_PageDown), unOnglet, {}, {}, {K::Key_Space, K::Key_PageDown}},
        {depl, tr("Écran précédent"), {}, touche(K::Key_PageUp), unOnglet, {}, {}, {K::Key_Backspace, MAJ | K::Key_Space, K::Key_PageUp}},
        {depl, tr("Défiler à gauche"), {K::Key_H}, defiler(-50, 0), unOnglet},
        {depl, tr("Défiler en bas"), {K::Key_J}, defiler(0, 50), unOnglet},
        {depl, tr("Défiler en haut"), {K::Key_K}, defiler(0, -50), unOnglet},
        {depl, tr("Défiler à droite"), {K::Key_L}, defiler(50, 0), unOnglet},

        {cof, tr("Filtrer les fichiers"), {CTRL | MAJ | K::Key_F}, [this] { chercherDansLeCoffre(Arborescence::Noms); }, unCoffre},
        {cof, tr("Chercher dans les textes"), {CTRL | ALT | K::Key_F}, [this] { chercherDansLeCoffre(Arborescence::DansLesTextes); }, unCoffre},
        {cof, tr("Actualiser"), {K::Key_F5}, [this] { m_arborescence->actualiser(); }, unCoffre},
        {cof, {}},
        {cof, tr("Nouveau coffre…"), {}, [this] { nouveauCoffre(); }},
        {cof, tr("Modifier ce coffre…"), {}, [this] { modifierCoffre(); }, unCoffre},
        {cof, tr("Retirer ce coffre…"), {}, [this] { retirerCoffre(); }, unCoffre},

        {ong, tr("Onglet suivant"), {CTRL | K::Key_Tab}, voisin(1), plusieurs},
        {ong, tr("Onglet précédent"), {CTRL | MAJ | K::Key_Tab}, voisin(-1), plusieurs, {}, {CTRL | MAJ | K::Key_Backtab}},
        {ong, tr("Fichier consulté précédemment"), {ALT | MAJ | K::Key_Left}, [this] { pdfPrecedent(); }, [this] { return !m_avant.isEmpty(); }},
        {ong, tr("Fichier consulté ensuite"), {ALT | MAJ | K::Key_Right}, [this] { pdfSuivant(); }, [this] { return !m_apres.isEmpty(); }},

        {aide, tr("Prise en main"), {K::Key_F1}, [this] { prendreEnMain(); }},
        {aide, tr("Signaler un problème"), {}, [this] { ouvrirAdresse(Aide::PROBLEMES); }},
        {aide, {}},
        {aide, tr("À propos de pdfCoffre"), {}, [this] { Aide::aPropos(this, [this](const QString &a) { ouvrirAdresse(a); })->open(); }},
    };
}

void Fenetre::construireMenus()
{
    menuBar()->setNativeMenuBar(false); // toujours dans la fenêtre
    QMenu *m = nullptr;
    for (const Commande &c : commandes()) {
        if (!m || m->title() != c.menu)
            m = menuBar()->addMenu(c.menu);
        if (c.texte.isEmpty()) {
            m->addSeparator();
            continue;
        }
        for (const QKeySequence &t : c.touches + c.variantes)
            connect(new QShortcut(t, this), &QShortcut::activated, this, c.action);
        // Les touches sont écrites, et non confiées au menu : elles marchent aussi quand il est caché.
        QStringList touches;
        for (const QKeySequence &t : c.deLaVue + c.touches)
            touches << nomTouche(t);
        auto *a = m->addAction(touches.isEmpty() ? c.texte : c.texte + u'\t' + touches.join(tr("  ou  ")), this, c.action);
        a->setCheckable(bool(c.coche));
        connect(m, &QMenu::aboutToShow, a, [a, c] {
            a->setEnabled(!c.possible || c.possible());
            if (c.coche)
                a->setChecked(c.coche());
        });
    }
    for (auto *a : menuBar()->actions()) {
        m = a->menu();
        if (m->title() == tr("&Affichage")) {
            QMenu *apparence = Theme::menu(m); // le même que celui du bouton
            apparence->setTitle(tr("Apparence"));
            m->addMenu(apparence);
        } else if (m->title() == tr("&Coffre")) {
            connect(m, &QMenu::aboutToShow, this, [this, m, liste = QVector<QAction *>()]() mutable {
                qDeleteAll(std::exchange(liste, {}));
                liste = ajouterCoffres(m);
                if (!liste.isEmpty())
                    liste.prepend(m->insertSeparator(liste.first()));
            });
        }
    }
}

// Clic droit dans un PDF ou un markdown : les commandes les plus utiles pour lui.
void Fenetre::menuFichier(Onglet *o, const QPoint &ecran, const ActionsLien &lien)
{
    auto *m = new QMenu(this);
    m->setAttribute(Qt::WA_DeleteOnClose);
    if (lien.suivre) {
        lien.remplir(m, o);
        m->addSeparator();
    }
    QVector<Commande> l = commandes();
    l.removeIf([&](const Commande &c) {
        return c.place < 0 || (c.place == 0 && !o->aSelection()) || (c.place >= 20 && !qobject_cast<OngletPdf *>(o));
    });
    std::sort(l.begin(), l.end(), [](const Commande &a, const Commande &b) { return a.place < b.place; });
    for (int i = 0; i < l.size(); ++i) {
        const Commande &c = l[i];
        if (i > 0 && c.place / 10 != l[i - 1].place / 10)
            m->addSeparator();
        auto *a = m->addAction(c.court + u'\t' + nomTouche((c.deLaVue + c.touches).first()), o, c.action);
        a->setEnabled(!c.possible || c.possible());
        a->setCheckable(bool(c.coche));
        a->setChecked(c.coche && c.coche());
    }
    m->addSeparator();
    if (auto *md = qobject_cast<OngletMarkdown *>(o)) {
        auto &t = Theme::instance();
        auto *lisible = m->addAction(tr("Longueur de ligne lisible"));
        lisible->setCheckable(true);
        lisible->setChecked(t.ligneLisible());
        connect(lisible, &QAction::triggered, &t, &Theme::definirLigneLisible);
        m->addSeparator();
        m->addAction(tr("Modifier dans l'éditeur habituel"), md, &OngletMarkdown::modifier);
    }
    m->addAction(tr("Ouvrir le dossier qui contient le fichier"), o, [this, o] { ouvrirDehors(QFileInfo(o->chemin()).path(), false); });
    m->popup(ecran);
}

// Alt seule, enfoncée puis relâchée, comme dans Firefox ; et le côté actif, qui
// suit le clic, ou la touche Tab.
bool Fenetre::eventFilter(QObject *o, QEvent *e)
{
    if (o == windowHandle() && m_enDeux) {
        if (e->type() == QEvent::MouseButtonPress) {
            if (Onglets *c = coteDe(childAt(static_cast<QMouseEvent *>(e)->position().toPoint())))
                activer(c);
        } else if (e->type() == QEvent::KeyPress) {
            if (const int k = static_cast<QKeyEvent *>(e)->key(); k == Qt::Key_Tab || k == Qt::Key_Backtab)
                QTimer::singleShot(0, this, [this] {
                    if (Onglets *c = coteDe(focusWidget()))
                        activer(c, false);
                });
        }
    }
    if (o == windowHandle())
        switch (e->type()) {
        case QEvent::ShortcutOverride: // annonce toute touche ; celle d'un raccourci (Alt+Gauche) n'arrive pas ensuite
            if (static_cast<QKeyEvent *>(e)->key() != Qt::Key_Alt)
                m_altSeule = false;
            break;
        case QEvent::KeyPress: {
            const auto *k = static_cast<QKeyEvent *>(e);
            if (!k->isAutoRepeat())
                m_altSeule = k->key() == Qt::Key_Alt && !(k->modifiers() & ~Qt::AltModifier) && !QApplication::activePopupWidget();
            break;
        }
        case QEvent::KeyRelease:
            if (const auto *k = static_cast<QKeyEvent *>(e); k->key() == Qt::Key_Alt && !k->isAutoRepeat() && std::exchange(m_altSeule, false))
                basculerMenu();
            break;
        case QEvent::Wheel: // de l'autre côté, elle fait défiler sans activer
            if (const Onglets *c = m_enDeux ? coteDe(childAt(static_cast<QWheelEvent *>(e)->position().toPoint())) : nullptr; c && c->count() > 0)
                static_cast<Onglet *>(c->currentWidget())->consulter();
            [[fallthrough]];
        case QEvent::MouseButtonPress:
        case QEvent::FocusOut: m_altSeule = false; break;
        default: break;
        }
    return QMainWindow::eventFilter(o, e);
}

void Fenetre::basculerMenu()
{
    if (isFullScreen()) // seulement pour cette fois
        menuBar()->setVisible(menuBar()->isHidden());
    else
        Theme::instance().definirBarreMenu(!Theme::instance().barreMenu());
}

void Fenetre::basculerPleinEcran()
{
    setWindowState(windowState() ^ Qt::WindowFullScreen); // garde l'état agrandi
    const bool oui = isFullScreen();
    disposer();
    for (Onglet *o : tous())
        o->masquerOutils(oui);
}

Onglet *Fenetre::affiche() const { return qobject_cast<Onglet *>(m_onglets->currentWidget()); }
OngletPdf *Fenetre::courant() const { return qobject_cast<OngletPdf *>(m_onglets->currentWidget()); }
int Fenetre::nbOnglets() const { return m_cotes[0]->count() + m_cotes[1]->count(); }

QVector<Onglet *> Fenetre::tous() const
{
    QVector<Onglet *> r;
    for (const Onglets *c : m_cotes)
        for (int i = 0; i < c->count(); ++i)
            if (auto *o = static_cast<Onglet *>(c->widget(i))) // pendant une fermeture, la barre en compte un de trop
                r << o;
    return r;
}

OngletPdf *Fenetre::ouvrir(const QString &chemin, const std::optional<PdfDest> &dest, Onglets *cote)
{
    if (!cote)
        cote = coteEnAttente() ? coteEnAttente() : m_onglets;
    if (auto *o = qobject_cast<OngletPdf *>(trouver(chemin, cote))) {
        montrer(o);
        if (dest) {
            o->retenir();
            o->allerADest(*dest);
        }
        return o;
    }
    auto *o = nouveauPdf(chemin, dest, cote);
    montrer(o);
    majPage();
    return o;
}

// Le même PDF dans un autre onglet, à droite de celui-ci.
void Fenetre::ouvrirVoisin(OngletPdf *o, const PdfDest &dest)
{
    Onglets *cote = coteDe(o);
    auto *n = nouveauPdf(o->chemin(), dest, cote);
    cote->tabBar()->moveTab(cote->indexOf(n), cote->indexOf(o) + 1);
    montrer(n);
    majPage();
}

// L'onglet qui montre ce fichier, même par un autre chemin ; nullptr : aucun.
// S'il y en a plusieurs : celui qui est affiché de ce côté, ou le dernier lu.
Onglet *Fenetre::trouver(const QString &chemin, const Onglets *cote) const
{
    const QString vrai = vraiChemin(chemin);
    Onglet *r = nullptr;
    for (Onglet *o : tous()) {
        if ((cote && coteDe(o) != cote) || vraiChemin(o->chemin()) != vrai)
            continue;
        if (cote && o == cote->currentWidget())
            return o;
        if (!r || o->lu() > r->lu())
            r = o;
    }
    return r;
}

// Un fichier ouvert plusieurs fois : le titre de ses onglets dit où en est chacun.
void Fenetre::majCopies()
{
    const auto l = tous();
    QStringList vrais;
    for (const Onglet *o : l)
        vrais << vraiChemin(o->chemin());
    for (int i = 0; i < l.size(); ++i) {
        l[i]->definirCopie(vrais.count(vrais[i]) > 1);
        majTitreOnglet(l[i]);
    }
}

void Fenetre::majTitreOnglet(Onglet *o)
{
    Onglets *cote = coteDe(o);
    if (!cote)
        return;
    QString t = QFileInfo(o->chemin()).completeBaseName();
    if (const QString ici = o->copie() ? o->endroit() : QString(); !ici.isEmpty())
        t += Style::separation() + ici;
    t.replace(QLatin1Char('&'), QStringLiteral("&&"));
    if (const int i = cote->indexOf(o); cote->tabText(i) != t)
        cote->setTabText(i, t);
}

OngletPdf *Fenetre::nouveauPdf(const QString &chemin, const std::optional<PdfDest> &dest, Onglets *cote)
{
    auto *o = new OngletPdf(QDir::cleanPath(QFileInfo(chemin).absoluteFilePath()), dest, this);
    connect(o, &OngletPdf::lienActive, this, [this, o](const PdfLien &l) { suivreLien(o, l); });
    connect(o, &OngletPdf::lienDansOnglet, this, [this, o](const PdfDest &d) { ouvrirVoisin(o, d); });
    if (m_enDeux && !m_restaure)
        o->definirSommaireVoulu(false); // la place manque : F9 le montre
    if (const auto *deja = m_restaure ? nullptr : qobject_cast<OngletPdf *>(trouver(chemin))) {
        o->imiter(*deja);
        if (dest)
            o->allerADest(*dest);
    }
    ajouterOnglet(o, cote);
    return o;
}

OngletMarkdown *Fenetre::nouveauMarkdown(const QString &chemin, Onglets *cote)
{
    auto *o = new OngletMarkdown(QDir::cleanPath(QFileInfo(chemin).absoluteFilePath()), m_coffre.dossiers, this);
    connect(o, &OngletMarkdown::adresseVisee, this, &Fenetre::ouvrirAdresse);
    connect(o, &OngletMarkdown::probleme, this, &Fenetre::prevenir);
    connect(o, &OngletMarkdown::modifier, this, [this, o] { ouvrirDehors(o->chemin(), false); });
    connect(o, &OngletMarkdown::fichiersVises, this, [this, o](const QStringList &f, const QString &ancre) { suivreFichiers(o, f, ancre); });
    if (const auto *deja = m_restaure ? nullptr : qobject_cast<OngletMarkdown *>(trouver(chemin)))
        o->imiter(*deja);
    ajouterOnglet(o, cote);
    return o;
}

Onglet *Fenetre::nouvelOnglet(const QString &chemin, Onglets *cote)
{
    if (Entree::genreDe(QFileInfo(chemin).suffix()) == Entree::Markdown)
        return nouveauMarkdown(chemin, cote);
    return nouveauPdf(chemin, {}, cote);
}

OngletMarkdown *Fenetre::ouvrirMarkdown(const QString &chemin, const QString &ancre, Onglets *cote)
{
    if (!cote)
        cote = coteEnAttente() ? coteEnAttente() : m_onglets;
    auto *o = qobject_cast<OngletMarkdown *>(trouver(chemin, cote));
    const bool nouveau = !o;
    if (nouveau)
        o = nouveauMarkdown(chemin, cote);
    if (!ancre.isEmpty())
        o->allerAncre(ancre);
    montrer(o);
    if (nouveau)
        majPage();
    return o;
}

Onglet *Fenetre::retrouver(const QString &chemin)
{
    Onglet *o = trouver(chemin);
    if (!o)
        return ouvrirFichier(chemin);
    montrer(o);
    return o;
}

Onglet *Fenetre::ouvrirFichier(const QString &chemin, Onglets *cote)
{
    if (Entree::genreDe(QFileInfo(chemin).suffix()) == Entree::Markdown)
        return ouvrirMarkdown(chemin, {}, cote);
    return ouvrir(chemin, {}, cote);
}

void Fenetre::ajouterOnglet(Onglet *o, Onglets *cote)
{
    o->masquerOutils(isFullScreen());
    connect(o, &Onglet::etatChange, this, [this] {
        majCotes();
        Seance::instance().noter();
    });
    connect(o, &Onglet::endroitChange, this, [this, o] {
        if (o->copie())
            m_etiquettes.start();
    });
    connect(o, &Onglet::menuDemande, this, [this, o](const QPoint &ecran, const ActionsLien &lien) {
        menuFichier(o, ecran, lien);
    });
    poser(o, cote);
    const auto place = std::find_if(m_division.begin(), m_division.end(), [&](const Place &p) { return !p.onglet && vraiChemin(p.chemin) == vraiChemin(o->chemin()); });
    if (place != m_division.end())
        place->onglet = o;
    // Rouvert autrement, il n'est plus à rouvrir.
    const auto ferme = std::find_if(m_fermes.rbegin(), m_fermes.rend(), [&](const Ferme &f) { return vraiChemin(f.chemin) == vraiChemin(o->chemin()); });
    if (ferme != m_fermes.rend())
        m_fermes.erase(std::next(ferme).base());
    if (!m_restaure) // sinon une seule fois, à la fin
        majCopies();
    majCotes();
}

void Fenetre::poser(Onglet *o, Onglets *cote, int rang)
{
    const int i = cote->insertTab(rang, o, QString());
    majTitreOnglet(o);
    cote->setTabToolTip(i, o->chemin().toHtmlEscaped());
    majCouverture(o);
}

void Fenetre::majCouverture(Onglet *o)
{
    Onglets *cote = coteDe(o);
    const int i = cote->indexOf(o);
    const QImage c = qobject_cast<OngletPdf *>(o) ? Fiches::instance().de(o->chemin()).couverture : QImage();
    const QIcon actuelle = cote->tabIcon(i);
    if (c.isNull() ? actuelle.isNull() : cote->tabBar()->tabData(i).toLongLong() != c.cacheKey()) {
        cote->tabBar()->setTabData(i, c.cacheKey());
        cote->setTabIcon(i, c.isNull() ? icone("document") : QIcon(QPixmap::fromImage(c)));
    }
}

void Fenetre::fermer(Onglet *o)
{
    if (!o)
        return;
    Onglets *cote = coteDe(o);
    m_fermes.append({o->chemin(), o->etatCopie(), cote == m_cotes[1], cote->indexOf(o)});
    if (m_fermes.size() > MAX_FERMES)
        m_fermes.removeFirst();
    if (cote->count() == 1)
        retenirDivision();
    for (Place &p : m_division)
        if (p.onglet == o)
            p = {nullptr, o->chemin(), o->etatCopie(), p.droite, p.affiche};
    m_navigue = true;
    cote->removeTab(cote->indexOf(o));
    if (cote->count() == 0)
        recoller();
    m_navigue = false;
    // Un fichier fermé sort de l'historique, sans laisser deux fois de suite le même.
    for (auto *h : {&m_avant, &m_apres}) {
        h->removeAll(o);
        h->erase(std::unique(h->begin(), h->end()), h->end());
        while (!h->isEmpty() && h->last() == m_actuel)
            h->removeLast();
    }
    delete o; // enregistre la position de lecture
    majCopies();
    majHistorique();
    majPage();
}

void Fenetre::rouvrirOnglet()
{
    QStringList absents;
    while (!m_fermes.isEmpty()) {
        const Ferme f = m_fermes.takeLast();
        if (!QFileInfo(f.chemin).isFile()) {
            absents << f.chemin;
            continue;
        }
        Onglets *cote = m_enDeux ? m_cotes[f.droite] : m_onglets;
        Onglet *o = nouvelOnglet(f.chemin, cote);
        o->restaurerCopie(f.etat);
        cote->tabBar()->moveTab(cote->indexOf(o), std::min(f.rang, cote->count() - 1));
        montrer(o);
        majPage();
        break;
    }
    annoncerAbsents(absents);
}

// --- Copie, impression, historique ---

void Fenetre::enregistrerCopie()
{
    if (!affiche())
        return;
    const QString source = affiche()->chemin(), extension = u'.' + QFileInfo(source).suffix();
    QString cible = demanderCopie(QFileInfo(source).fileName());
    if (cible.isEmpty())
        return;
    if (QFileInfo(cible).suffix().isEmpty()) {
        cible += extension;
        if (QFileInfo::exists(cible) && !confirmer(tr("Ce fichier existe déjà :\n%1").arg(cible), tr("Le remplacer")))
            return;
    }
    if (Sortie::memeFichier(source, cible))
        return prevenir(tr("C'est le fichier d'origine, qui n'est jamais modifié. Choisir un autre nom ou un autre dossier."));
    enFond(this, [source, cible] { return Sortie::copier(source, cible); }, [this](const QString &echec) {
        if (!echec.isEmpty())
            prevenir(echec);
    });
}

void Fenetre::imprimer()
{
    Onglet *o = affiche();
    if (!o || !o->estCharge())
        return;
    const auto *pdf = qobject_cast<OngletPdf *>(o);
    const int pages = pdf ? pdf->vue()->infos().nbPages() : 0;
    QPrinter p(QPrinter::HighResolution);
    p.setDocName(QFileInfo(o->chemin()).completeBaseName());
    p.setCreator(QStringLiteral("pdfCoffre"));
    if (pages > 0) // comme sa première page
        p.setPageSize(QPageSize(pdf->vue()->infos().tailles.first(), QPageSize::Point, {}, QPageSize::FuzzyOrientationMatch));
    if (!choisirImpression(p, pages))
        return;
    if (Sortie::memeFichier(o->chemin(), p.outputFileName()))
        return prevenir(tr("C'est le fichier d'origine, qui n'est jamais modifié. Choisir un autre nom ou un autre dossier."));
    Sortie::retirerPages(p);
    const QString aucune = tr("Aucune des pages demandées n'existe dans ce fichier.");
    if (auto *md = qobject_cast<OngletMarkdown *>(o)) {
        if (p.printRange() == QPrinter::PageRange && p.pageRanges().isEmpty() && p.fromPage() > 0) {
            QPageRanges choix;
            choix.addRange(p.fromPage(), std::max(p.fromPage(), p.toPage()));
            p.setPageRanges(choix);
        }
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const int n = md->vue()->imprimer(p);
        QApplication::restoreOverrideCursor();
        if (n <= 0)
            prevenir(n < 0 ? tr("L'impression a échoué.") : aucune);
        return;
    }
    const auto choisies = Sortie::pagesChoisies(p, pages, pdf->vue()->pageCourante());
    if (!choisies)
        return prevenir(aucune);
    enFond(this, [i = Sortie::preparer(p, o->chemin(), pdf->motDePasse(), *choisies, pages)] { return Sortie::imprimer(i); }, [this](const QString &echec) {
        if (!echec.isEmpty())
            prevenir(echec);
    });
}

void Fenetre::effacerHistorique()
{
    const auto positions = demanderEffacement();
    if (!positions)
        return;
    Lecture::effacer(*positions);
    Vignettes::effacer();
    for (Fenetre *f : ouvertes())
        f->m_fermes.clear();
    Seance::instance().oublier();
    Fiches::instance().relirePositions();
    for (Fenetre *f : ouvertes())
        f->m_accueil->rafraichir();
}

void Fenetre::prendreEnMain()
{
    if (!m_aide)
        m_aide = Aide::priseEnMain(this, [this](const QString &a) { ouvrirAdresse(a); });
    m_aide->show();
    m_aide->raise();
    m_aide->activateWindow();
}

void Fenetre::choisirFichiers()
{
    const auto *o = affiche();
    for (const QString &c : demanderFichiers(o ? QFileInfo(o->chemin()).path() : QDir::homePath()))
        ouvrirFichier(c);
}

QStringList Fenetre::demanderFichiers(const QString &dossier)
{
    const QString pdf = QStringLiteral("*.pdf *.PDF"), md = QStringLiteral("*.md *.MD *.markdown");
    return QFileDialog::getOpenFileNames(this, tr("Ouvrir un PDF ou un markdown"), dossier,
                                         tr("PDF et markdown (%1 %2);;PDF (%1);;Markdown (%2)").arg(pdf, md));
}

// --- Fenêtre scindée ---

Onglets *Fenetre::nouveauCote(const QString &nom)
{
    auto *c = new Onglets(m_coupe);
    c->setObjectName(nom);
    c->definirInvite(tr("Ouvrir un fichier depuis les dossiers, ou avec Ctrl+O"));
    m_coupe->addWidget(c);
    connect(c, &QTabWidget::tabCloseRequested, this, [this, c](int i) { fermer(static_cast<Onglet *>(c->widget(i))); });
    connect(c, &QTabWidget::currentChanged, this, [this, c] {
        if (m_range)
            return;
        if (c == m_onglets)
            changer();
        else
            chargerAffiches();
        majCotes();
    });
    c->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(c->tabBar(), &QWidget::customContextMenuRequested, this, [this, c](const QPoint &p) { menuOnglet(c, p); });
    connect(c, &Onglets::depose, this, [this, c](QWidget *o, int rang) { deplacer(static_cast<Onglet *>(o), autreCote(c), rang); });
    connect(c, &Onglets::coupe, this, [this](QWidget *o, int moitie) { couper(static_cast<Onglet *>(o), moitie); });
    return c;
}

void Fenetre::menuOnglet(Onglets *cote, const QPoint &p)
{
    auto *o = static_cast<Onglet *>(cote->widget(cote->tabBar()->tabAt(p)));
    if (!o)
        return;
    activer(cote);
    auto *m = new QMenu(this);
    m->setAttribute(Qt::WA_DeleteOnClose);
    m->addAction(tr("Ouvrir à côté"), o, [this, o] { ouvrirACote(o->chemin(), o); });
    m->popup(cote->tabBar()->mapToGlobal(p));
}

Onglet *Fenetre::montre(int cote) const { return static_cast<Onglet *>(m_cotes[cote]->currentWidget()); }

Onglets *Fenetre::coteDe(const QWidget *w) const
{
    for (Onglets *c : m_cotes)
        if (w && (c == w || c->isAncestorOf(w)))
            return c;
    return nullptr;
}

Onglets *Fenetre::coteEnAttente() const { return m_enDeux && m_cotes[1]->count() == 0 ? m_cotes[1] : nullptr; }

// Un lien montre sa cible de l'autre côté : le fichier d'où il vient reste visible.
Onglets *Fenetre::coteDuLien(const Onglet *origine, const QString &cible) const
{
    if (!m_enDeux)
        return nullptr;
    return vraiChemin(cible) == vraiChemin(origine->chemin()) ? coteDe(origine) : autreCote(coteDe(origine));
}

void Fenetre::montrer(Onglet *o)
{
    Onglets *cote = coteDe(o);
    cote->setCurrentWidget(o);
    activer(cote);
}

void Fenetre::passer(Onglet *o, Onglets *cote, int rang)
{
    const QScopedValueRollback<bool> range(m_range, true);
    Onglets *de = coteDe(o);
    de->removeTab(de->indexOf(o));
    poser(o, cote, rang);
    cote->setCurrentWidget(o);
}

void Fenetre::deplacer(Onglet *o, Onglets *cote, int rang)
{
    const Onglets *de = coteDe(o);
    if (de->count() == 1)
        retenirDivision();
    passer(o, cote, rang);
    m_onglets = cote;
    if (de->count() == 0)
        return recoller();
    changer();
    majCotes();
}

void Fenetre::couper(Onglet *o, int cote)
{
    const auto l = tous();
    const qsizetype i = l.indexOf(o);
    setUpdatesEnabled(false);
    {
        const QScopedValueRollback<bool> range(m_range, true);
        separer();
        for (Onglet *x : l)
            if ((x == o) == (cote == 1))
                passer(x, m_cotes[1]);
        if (l.size() == 1) // seul : le même fichier en face
            nouvelOnglet(o->chemin(), m_cotes[!cote]);
        else
            m_cotes[!cote]->setCurrentWidget(l.value(i + 1, l.value(i - 1)));
        m_onglets = m_cotes[cote];
    }
    changer();
    majCotes();
    partager();
    setUpdatesEnabled(true);
}

void Fenetre::activer(Onglets *cote, bool clavier)
{
    if (cote == m_onglets || cote->count() == 0)
        return;
    m_onglets = cote;
    changer(clavier);
    majCotes();
}

void Fenetre::changer(bool clavier)
{
    auto *o = affiche();
    majTitre();
    m_arborescence->designer(o ? o->chemin() : QString());
    if (!m_navigue && m_actuel && o != m_actuel) {
        m_avant.append(m_actuel);
        if (m_avant.size() > 200)
            m_avant.removeFirst();
        m_apres.clear();
    }
    m_actuel = o;
    chargerAffiches();
    if (o && !m_restaure) {
        o->consulter();
        if (clavier) {
            o->prendreClavier();
            if (isActiveWindow() && !o->isAncestorOf(QApplication::focusWidget()))
                o->setFocus(); // pas encore lu : que les touches n'aillent pas ailleurs en attendant
        }
    }
    majHistorique();
    Seance::instance().noter();
}

void Fenetre::chargerAffiches()
{
    for (int c : {0, 1})
        if (auto *o = montre(c); o && !m_restaure)
            o->charger();
}

void Fenetre::mettreEnDeux(bool oui)
{
    if (oui && !m_enDeux && nbOnglets() > 0) {
        retrouverDivision();
        partager();
    } else if (!oui && m_enDeux) {
        retenirDivision();
        recoller();
    }
    majCotes(); // l'icône aussi, si rien n'a changé
    Seance::instance().noter();
}

void Fenetre::separer()
{
    m_enDeux = true;
    for (Onglets *c : m_cotes)
        c->definirVoisin(autreCote(c));
    m_cotes[1]->show();
}

// Tous les onglets dans une seule barre, sans en fermer aucun. Aussi quand un
// côté n'en a plus.
void Fenetre::recoller()
{
    if (!m_enDeux)
        return;
    for (Onglets *c : m_cotes)
        c->definirVoisin(nullptr);
    Onglet *o = affiche() ? affiche() : static_cast<Onglet *>(autreCote(m_onglets)->currentWidget());
    {
        const QScopedValueRollback<bool> range(m_range, true);
        setUpdatesEnabled(false);
        while (auto *x = static_cast<Onglet *>(m_cotes[1]->widget(0)))
            passer(x, m_cotes[0]);
        if (o)
            m_cotes[0]->setCurrentWidget(o);
        m_enDeux = false;
        m_onglets = m_cotes[0];
        m_cotes[1]->hide();
        setUpdatesEnabled(true);
    }
    changer();
    majCotes();
}

void Fenetre::retenirDivision()
{
    if (!m_enDeux || coteEnAttente())
        return; // la précédente reste à retrouver
    m_division.clear();
    for (Onglet *o : tous()) {
        const Onglets *cote = coteDe(o);
        const bool droite = cote == m_cotes[1], affiche = cote->currentWidget() == o;
        if (droite || affiche)
            m_division.append({o, o->chemin(), {}, droite, affiche});
    }
}

// Les onglets qui étaient à droite y retournent ; ceux ouverts depuis restent à
// gauche. Un côté dont tous les onglets ont été fermés retrouve celui qui y était
// affiché. La première fois, la droite attend un fichier.
void Fenetre::retrouverDivision()
{
    Onglet *lu = affiche();
    std::array<Onglet *, 2> montres{};
    setUpdatesEnabled(false);
    {
        const QScopedValueRollback<bool> range(m_range, true), restaure(m_restaure, true);
        const auto places = m_division; // rouvrir un fichier la modifie
        separer();
        for (Onglet *o : tous())
            for (const Place &p : places)
                if (p.onglet == o) {
                    if (p.droite)
                        passer(o, m_cotes[1]);
                    if (p.affiche)
                        montres[p.droite] = o;
                }
        for (int c : {0, 1})
            for (const Place &p : places)
                if (m_cotes[c]->count() == 0 && p.droite == (c == 1) && p.affiche && QFileInfo(p.chemin).isFile()) {
                    montres[c] = nouvelOnglet(p.chemin, m_cotes[c]);
                    if (!p.etat.isEmpty())
                        montres[c]->restaurerCopie(p.etat);
                }
        if (m_cotes[0]->count() == 0) // le fichier a disparu
            passer(lu, m_cotes[0]);
        m_onglets = coteDe(lu);
        for (int c : {0, 1}) {
            Onglet *o = m_cotes[c] == m_onglets ? lu : montres[c]; // celui qu'on lit reste affiché
            if (!o || coteDe(o) != m_cotes[c])
                for (Onglet *x : tous())
                    if (coteDe(x) == m_cotes[c] && (!o || coteDe(o) != m_cotes[c] || x->lu() > o->lu()))
                        o = x;
            if (o)
                m_cotes[c]->setCurrentWidget(o);
        }
    }
    majCopies();
    changer();
    setUpdatesEnabled(true);
}

// Des colonnes de même largeur : un document scindé en a deux.
void Fenetre::partager()
{
    const int g = milieu();
    m_coupe->setSizes({g, std::max(m_coupe->width() - m_coupe->handleWidth() - g, 0)});
}

int Fenetre::milieu() const
{
    const auto *g = montre(0), *d = montre(1);
    const int sg = g ? g->placeSommaire() : 0, sd = d ? d->placeSommaire() : 0;
    const int cg = g ? g->colonnes() : 1, cd = d ? d->colonnes() : 1;
    const int total = std::max(m_coupe->width() - m_coupe->handleWidth(), sg + sd + 100);
    return total - sd - (total - sg - sd) * cd / (cg + cd);
}

void Fenetre::majCotes()
{
    const auto enDouble = [](const Onglet *o) { return o && o->colonnes() > 1; };
    const bool trait = m_enDeux && (enDouble(montre(0)) || enDouble(montre(1)));
    for (Onglet *o : tous())
        o->definirCote(coteDe(o) == m_onglets, trait);
    for (Onglets *c : m_cotes) {
        const bool actif = c == m_onglets;
        const auto *o = static_cast<Onglet *>(c->currentWidget());
        c->montrerActif(actif, m_enDeux && isFullScreen() && o && !enDouble(o)); // un document scindé a déjà son trait
    }
    m_bACote->setEnabled(nbOnglets() > 0);
    m_bACote->setChecked(m_enDeux);
}

Onglet *Fenetre::ouvrirACote(const QString &chemin, const Onglet *modele)
{
    if (!affiche())
        return nullptr;
    const bool nouveau = !m_enDeux;
    const int avant = nbOnglets();
    if (nouveau)
        separer();
    Onglet *o = ouvrirFichier(chemin, coteEnAttente() ? coteEnAttente() : autreCote(m_onglets));
    if (modele && nbOnglets() > avant)
        o->imiter(*modele);
    o->prendreClavier();
    if (nouveau)
        partager();
    return o;
}

// --- Passage d'un fichier à l'autre ---

void Fenetre::changerDePdf(QVector<Onglet *> &depuis, QVector<Onglet *> &vers)
{
    if (depuis.isEmpty())
        return;
    auto *cible = depuis.takeLast();
    if (m_actuel)
        vers.append(m_actuel);
    m_navigue = true;
    montrer(cible);
    m_navigue = false;
    majHistorique();
}

void Fenetre::pdfPrecedent() { changerDePdf(m_avant, m_apres); }
void Fenetre::pdfSuivant() { changerDePdf(m_apres, m_avant); }

void Fenetre::majHistorique()
{
    m_bPrecedent->setEnabled(!m_avant.isEmpty());
    m_bSuivant->setEnabled(!m_apres.isEmpty());
}

// --- Coffres ---

void Fenetre::definirCoffre(const Coffre &c)
{
    m_coffre = c;
    if (!c.id.isEmpty()) {
        m_coffre.ouvert = QDateTime::currentDateTime();
        Coffres::enregistrer(m_coffre);
    }
    m_arborescence->definirCoffre(m_coffre);
    for (Onglet *x : tous())
        if (auto *o = qobject_cast<OngletMarkdown *>(x))
            o->definirCoffre(m_coffre.dossiers);
    if (auto *o = affiche())
        m_arborescence->designer(o->chemin());
    majTitre();
    majPage();
    Seance::instance().noter();
}

Fenetre *Fenetre::ouvrirCoffre(const Coffre &c, bool aZero)
{
    Fenetre *f = avecCoffre(c.id);
    if (f) {
        f->mettreDevant();
        if (surAccueil())
            close(); // il a rempli son rôle
        if (!aZero)
            return f;
        for (Onglet *o : f->tous())
            f->fermer(o);
        f->m_division.clear();
    } else if (m_coffre.id.isEmpty()) {
        f = this;
    } else {
        f = nouvelle(size());
        f->show();
    }
    const auto avant = aZero ? std::nullopt : Session::coffre(c.id);
    f->definirCoffre(c);
    QStringList absents;
    if (avant) {
        f->m_arborescence->deplier(avant->deplies);
        absents = f->restaurer(*avant, c);
    }
    if (f->nbOnglets() == 0) // sinon la fenêtre pourrait être vide
        f->montrerArborescence(true);
    f->annoncerAbsents(absents);
    return f;
}

void Fenetre::nouveauCoffre()
{
    if (auto c = editerCoffre({})) {
        if (!Coffres::enregistrer(*c))
            return prevenir(tr("Le coffre n'a pas pu être enregistré dans les réglages."));
        ouvrirCoffre(*c);
    }
}

void Fenetre::renommerCoffre(const QString &id)
{
    auto c = Coffres::trouver(id);
    const QString nom = c ? saisirNom(c->nom).trimmed() : QString();
    if (nom.isEmpty() || nom == c->nom)
        return;
    c->nom = nom;
    Coffres::enregistrer(*c);
    if (Fenetre *f = avecCoffre(id)) {
        f->m_coffre.nom = nom;
        f->m_arborescence->renommer(nom);
        f->majTitre();
    }
    m_accueil->rafraichir();
}

void Fenetre::modifierCoffre(const QString &id)
{
    const auto ancien = Coffres::trouver(id);
    auto c = ancien ? editerCoffre(*ancien) : std::nullopt;
    if (!c)
        return;
    if (Fenetre *f = avecCoffre(id))
        f->definirCoffre(*c);
    else
        Coffres::enregistrer(*c);
    m_accueil->rafraichir();
}

void Fenetre::retirerCoffre(const QString &id)
{
    const auto c = Coffres::trouver(id);
    if (!c
        || !confirmer(tr("Retirer le coffre « %1 » de la liste ?\n\nSes dossiers et ses fichiers ne sont pas touchés.").arg(c->nom), tr("Retirer")))
        return;
    Fenetre *f = avecCoffre(id);
    Coffres::retirer(id);
    Session::oublier(id);
    if (f)
        f->definirCoffre({});
    m_accueil->rafraichir();
}

void Fenetre::relocaliserDossier(const QString &ancien)
{
    // Part du plus proche dossier parent qui existe encore.
    QString depart = QFileInfo(ancien).path();
    while (!QFileInfo(depart).isDir() && depart != u"/")
        depart = QFileInfo(depart).path();
    const QString choix = choisirDossier(tr("Où se trouve maintenant « %1 » ?").arg(QFileInfo(ancien).fileName()), depart);
    if (choix.isEmpty())
        return;
    const QString nouveau = QDir::cleanPath(choix);
    Coffre c = m_coffre;
    for (const QString &d : std::as_const(c.dossiers))
        if (d != ancien && Coffres::memeDossier(d, nouveau))
            return prevenir(tr("Ce dossier est déjà dans le coffre :\n%1").arg(nouveau));
    std::replace(c.dossiers.begin(), c.dossiers.end(), ancien, nouveau);
    for (Fenetre *f : ouvertes()) {
        for (Onglet *o : f->tous()) {
            if (!o->chemin().startsWith(ancien + QLatin1Char('/')))
                continue;
            const QString la = nouveau + o->chemin().mid(ancien.size());
            if (QFileInfo(la).isFile()) {
                o->definirChemin(la);
                Onglets *cote = f->coteDe(o);
                cote->setTabToolTip(cote->indexOf(o), la.toHtmlEscaped());
            }
        }
        for (Place &p : f->m_division)
            if (const QString la = nouveau + p.chemin.mid(ancien.size()); p.chemin.startsWith(ancien + QLatin1Char('/')) && QFileInfo(la).isFile())
                p.chemin = la;
        for (Ferme &p : f->m_fermes)
            if (const QString la = nouveau + p.chemin.mid(ancien.size()); p.chemin.startsWith(ancien + QLatin1Char('/')) && QFileInfo(la).isFile())
                p.chemin = la;
    }
    for (Fenetre *f : ouvertes())
        f->majCopies();
    Lecture::deplacer(ancien, QFileInfo(nouveau).canonicalFilePath()); // garde les pages lues
    Fiches::instance().relirePositions();
    definirCoffre(c);
}

void Fenetre::retirerDossier(const QString &dossier)
{
    if (!confirmer(tr("Retirer ce dossier du coffre ?\n%1\n\nLe dossier et ses fichiers ne sont pas touchés.").arg(dossier), tr("Retirer")))
        return;
    Coffre c = m_coffre;
    c.dossiers.removeAll(dossier);
    definirCoffre(c);
}

void Fenetre::annoncerChangements(const Changements &c)
{
    // Fichiers ouverts depuis ce coffre et qui ne sont plus à leur place.
    QVector<Onglet *> perdus;
    for (Onglet *o : tous()) {
        const bool duCoffre = std::any_of(m_coffre.dossiers.begin(), m_coffre.dossiers.end(), [o](const QString &d) {
            return o->chemin().startsWith(d + QLatin1Char('/'));
        });
        if (duCoffre && !QFileInfo(o->chemin()).isFile())
            perdus << o;
    }
    if (c.aucun() && perdus.isEmpty()) {
        m_arborescence->appliquerActualisation();
        return prevenir(tr("Aucun changement dans le coffre « %1 ».").arg(m_coffre.nom));
    }

    QStringList texte{tr("Le coffre « %1 » a changé.").arg(m_coffre.nom)};
    const auto liste = [&](const QString &titre, const QStringList &l) {
        constexpr int MAX = 8;
        if (l.isEmpty())
            return;
        texte << QString() << tr("%1 (%2) :").arg(titre).arg(l.size());
        for (const QString &x : l.mid(0, MAX))
            texte << QStringLiteral("  • ") + x;
        if (l.size() > MAX)
            texte << tr("  … et %1 autres").arg(l.size() - MAX);
    };
    const auto courts = [this](const QStringList &l) {
        QStringList r;
        for (const QString &x : l)
            r << m_arborescence->cheminCourt(x);
        return r;
    };
    QStringList deplaces;
    for (const auto &[ancien, nouveau] : c.deplaces)
        deplaces << tr("%1 → %2").arg(m_arborescence->cheminCourt(ancien), m_arborescence->cheminCourt(QFileInfo(nouveau).path()));
    liste(tr("Dossiers introuvables"), c.absents);
    liste(tr("Ajoutés"), courts(c.ajoutes));
    liste(tr("Déplacés"), deplaces);
    liste(tr("Disparus"), courts(c.disparus));

    if (perdus.isEmpty()) {
        m_arborescence->appliquerActualisation();
        return prevenir(texte.join(QLatin1Char('\n')));
    }
    QStringList noms;
    for (const auto *o : std::as_const(perdus))
        noms << QFileInfo(o->chemin()).completeBaseName();
    liste(tr("Attention, fichiers ouverts qui ne sont plus à leur place et qui seront fermés"), noms);
    if (!confirmer(texte.join(QLatin1Char('\n')), tr("Actualiser et fermer")))
        return; // rien ne change ; les mêmes changements seront annoncés la prochaine fois
    for (auto *o : std::as_const(perdus))
        fermer(o);
    m_arborescence->appliquerActualisation();
}

void Fenetre::montrerArborescence(bool oui)
{
    m_arbreVoulu = oui;
    Seance::instance().noter();
    disposer();
}

// Selon que l'arborescence est montrée, masquée, ou que l'écran est plein.
void Fenetre::disposer()
{
    const bool plein = isFullScreen(), aCote = !m_arbreVoulu;
    menuBar()->setVisible(Theme::instance().barreMenu() && !plein);
    if (aCote != (m_cotes[0]->cornerWidget(Qt::TopLeftCorner) == m_icones)) {
        if (aCote) {
            m_cotes[0]->setCornerWidget(m_icones, Qt::TopLeftCorner);
        } else {
            m_cotes[0]->setCornerWidget(nullptr, Qt::TopLeftCorner);
            static_cast<QVBoxLayout *>(m_gauche->layout())->insertWidget(0, m_icones);
        }
    }
    m_icones->setHidden(plein);
    for (Onglets *c : m_cotes)
        c->tabBar()->setHidden(plein);
    m_gauche->setVisible(m_arbreVoulu && !plein);
    majCotes();
}

// Clic dans l'arborescence : PDF et markdown ici, le reste dans l'application habituelle.
void Fenetre::chercherDansLeCoffre(Arborescence::Recherche ou)
{
    if (m_coffre.id.isEmpty())
        return;
    montrerArborescence(true);
    m_gauche->show(); // même en plein écran
    m_arborescence->saisirFiltre(ou);
}

void Fenetre::choisirFichier(const QString &chemin)
{
    const auto genre = Entree::genreDe(QFileInfo(chemin).suffix());
    if (genre == Entree::Pdf || genre == Entree::Markdown)
        ouvrirFichier(chemin)->prendreClavier();
    else
        ouvrirDehors(chemin, false);
}

QVector<QAction *> Fenetre::ajouterCoffres(QMenu *m)
{
    QVector<QAction *> r;
    for (const Coffre &c : Coffres::lister()) {
        auto *a = m->addAction(QString(c.nom).replace(QLatin1Char('&'), QStringLiteral("&&")), this, [this, c] { ouvrirCoffre(c); });
        a->setCheckable(true);
        a->setChecked(c.id == m_coffre.id);
        r << a;
    }
    return r;
}

void Fenetre::menuCoffres()
{
    auto *m = new QMenu(this);
    m_arborescence->boutonCoffre()->setMenu(m);
    // Relu à chaque ouverture : une autre fenêtre a pu changer la liste.
    const auto remplir = [this, m] {
        m->clear();
        ajouterCoffres(m);
        m->addSeparator();
        m->addAction(tr("Accueil"), this, &Fenetre::montrerAccueil);
        m->addAction(tr("Nouveau coffre…"), this, &Fenetre::nouveauCoffre);
        auto *modifier = m->addAction(tr("Modifier ce coffre…"), this, qOverload<>(&Fenetre::modifierCoffre));
        auto *retirer = m->addAction(tr("Retirer ce coffre…"), this, qOverload<>(&Fenetre::retirerCoffre));
        modifier->setEnabled(!m_coffre.id.isEmpty());
        retirer->setEnabled(!m_coffre.id.isEmpty());
    };
    connect(m, &QMenu::aboutToShow, this, remplir);
    remplir();
}

QString Fenetre::choisirDossier(const QString &titre, const QString &depart)
{
    return QFileDialog::getExistingDirectory(this, titre, depart);
}

std::optional<Coffre> Fenetre::editerCoffre(const Coffre &c)
{
    QString depart = c.dossiers.isEmpty() ? QDir::homePath() : QFileInfo(c.dossiers.last()).path();
    EditeurCoffre d(c, [this, &depart] {
        const QString choix = choisirDossier(tr("Ajouter un dossier au coffre"), depart);
        if (!choix.isEmpty())
            depart = QFileInfo(choix).path();
        return choix;
    }, this);
    return d.exec() == QDialog::Accepted ? std::optional(d.resultat()) : std::nullopt;
}

QString Fenetre::saisirNom(const QString &actuel)
{
    return QInputDialog::getText(this, tr("Renommer le coffre"), tr("Nom du coffre :"), QLineEdit::Normal, actuel);
}

// --- Accueil et séance ---

QVector<Fenetre *> Fenetre::ouvertes()
{
    QVector<Fenetre *> r;
    for (QWidget *w : QApplication::topLevelWidgets())
        if (auto *f = qobject_cast<Fenetre *>(w); f && f->isVisible())
            (f->isActiveWindow() ? r.append(f) : r.prepend(f)); // l'active en dernier
    return r;
}

Fenetre *Fenetre::avecCoffre(const QString &id)
{
    for (Fenetre *f : ouvertes())
        if (!id.isEmpty() && f->m_coffre.id == id)
            return f;
    return nullptr;
}

Fenetre *Fenetre::avecFichier(const QString &chemin)
{
    for (Fenetre *f : ouvertes())
        if (f->trouver(chemin))
            return f;
    return nullptr;
}

Fenetre *Fenetre::nouvelle(const QSize &taille)
{
    auto *f = new Fenetre;
    f->setAttribute(Qt::WA_DeleteOnClose);
    if (taille.isValid()) {
        f->resize(taille);
    } else if (const auto &avant = Seance::instance().precedente(); !avant.isEmpty()) { // taille de la dernière fois
        f->restoreGeometry(avant.last().geometrie);
        f->setWindowState(f->windowState() & ~Qt::WindowFullScreen);
    }
    return f;
}

Fenetre *Fenetre::sansCoffre()
{
    for (Fenetre *f : ouvertes())
        if (f->m_coffre.id.isEmpty())
            return f;
    return nouvelle({});
}

Fenetre *Fenetre::montrerAccueil()
{
    Fenetre *la = nullptr;
    QSize taille;
    for (Fenetre *f : ouvertes()) {
        if (f->surAccueil())
            la = f;
        if (!f->isMaximized() && !f->isFullScreen())
            taille = f->size();
    }
    if (!la)
        la = nouvelle(taille);
    la->mettreDevant();
    return la;
}

void Fenetre::mettreDevant()
{
    setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
}

bool Fenetre::surAccueil() const { return m_pages->currentWidget() == m_accueil; }

void Fenetre::majPage()
{
    const bool accueil = m_coffre.id.isEmpty() && nbOnglets() == 0;
    if (!accueil && surAccueil() && m_coffre.id.isEmpty())
        montrerArborescence(false); // un PDF ouvert directement, sans coffre
    m_pages->setCurrentWidget(accueil ? static_cast<QWidget *>(m_accueil) : m_partage);
    if (auto *o = affiche(); o && !m_restaure)
        o->prendreClavier();
}

EtatFenetre Fenetre::etat() const
{
    EtatFenetre e;
    e.coffre = m_coffre.id;
    const auto l = tous();
    for (const Onglet *x : l) {
        if (x->copie())
            e.copies[QString::number(e.onglets.size())] = x->etatCopie();
        e.onglets << x->chemin();
        const auto *o = qobject_cast<const OngletPdf *>(x);
        if (o && o->doubleVue())
            e.doubles[o->chemin()] = o->etatDouble();
        if (o && !o->sommaireVoulu())
            e.sansSommaire << o->chemin();
    }
    e.actif = int(l.indexOf(affiche()));
    if (m_enDeux && !coteEnAttente()) {
        e.gauche = m_cotes[0]->count();
        e.autre = int(l.indexOf(montre(!coteActif())));
        const auto t = m_coupe->sizes();
        e.part = double(t[0]) / std::max(1, t[0] + t[1]);
    } else {
        for (const Place &p : m_division) {
            QJsonObject x{{"droite", p.droite}, {"affiche", p.affiche}};
            if (p.onglet) {
                x[u"rang"] = int(l.indexOf(p.onglet));
            } else {
                x[u"chemin"] = p.chemin;
                x[u"etat"] = p.etat;
            }
            e.division.append(x);
        }
    }
    e.deplies = m_arborescence->deplies();
    e.geometrie = saveGeometry();
    e.partage = m_partage->saveState();
    e.arborescence = m_arbreVoulu;
    return e;
}

QStringList Fenetre::restaurer(const EtatFenetre &e, const std::optional<Coffre> &coffre)
{
    if (m_coffre.id.isEmpty() && nbOnglets() == 0) {
        restoreGeometry(e.geometrie);
        setWindowState(windowState() & ~Qt::WindowFullScreen);
        if (coffre)
            definirCoffre(*coffre);
        m_arborescence->deplier(e.deplies);
    }
    const auto deja = tous();
    // Seul l'onglet affiché est lu tout de suite ; les autres le seront quand on y viendra.
    m_restaure = m_navigue = true;
    QStringList absents;
    Onglet *actif = nullptr, *autre = nullptr;
    QVector<Onglet *> parRang(e.onglets.size()); // nul s'il est introuvable
    const bool enDeux = e.gauche > 0 && !m_enDeux;
    if (enDeux)
        separer();
    for (int i = 0; i < e.onglets.size(); ++i) {
        Onglets *cote = m_enDeux && e.gauche > 0 ? m_cotes[i >= e.gauche] : m_onglets;
        const QString &c = e.onglets[i];
        if (!QFileInfo(c).isFile()) {
            absents << c;
            continue;
        }
        if (const auto la = std::find_if(deja.begin(), deja.end(), [&](const Onglet *o) { return vraiChemin(o->chemin()) == vraiChemin(c); }); la != deja.end()) {
            parRang[i] = *la;
            if (i == e.actif)
                actif = *la;
            continue;
        }
        Onglet *o = parRang[i] = nouvelOnglet(c, cote);
        if (const QJsonObject copie = e.copies[QString::number(i)].toObject(); !copie.isEmpty()) {
            o->restaurerCopie(copie);
        } else if (auto *pdf = qobject_cast<OngletPdf *>(o)) {
            pdf->restaurerDouble(e.doubles[c].toObject());
            pdf->definirSommaireVoulu(!e.sansSommaire.contains(c));
        }
        if (i == e.actif || !actif)
            actif = o;
        if (i == e.autre)
            autre = o;
    }
    if (autre)
        coteDe(autre)->setCurrentWidget(autre);
    if (actif)
        montrer(actif);
    if (enDeux) {
        m_coupe->setSizes({qRound(e.part * 10000), qRound((1 - e.part) * 10000)});
        if (m_cotes[0]->count() == 0 || m_cotes[1]->count() == 0)
            recoller(); // les fichiers d'un côté ont disparu
    }
    if (!e.division.isEmpty()) {
        m_division.clear();
        for (const auto &v : e.division) {
            const int rang = v[u"rang"].toInt(-1);
            m_division.append({parRang.value(rang), e.onglets.value(rang, v[u"chemin"].toString()), v[u"etat"].toObject(), v[u"droite"].toBool(), v[u"affiche"].toBool()});
        }
    }
    majCopies();
    majPage();
    montrerArborescence(coffre && e.arborescence);
    m_partage->restoreState(e.partage);
    m_partage->setHandleWidth(1); // l'état enregistré contient aussi l'ancienne largeur
    m_restaure = m_navigue = false;
    if (auto *o = affiche()) {
        m_arborescence->designer(o->chemin());
        chargerAffiches();
        o->consulter();
        o->prendreClavier();
    }
    return absents;
}

void Fenetre::reprendre()
{
    Fenetre *libre = surAccueil() ? this : nullptr, *derniere = nullptr;
    QStringList absents;
    for (const EtatFenetre &e : Seance::instance().reprendre()) {
        const auto c = e.coffre.isEmpty() ? std::nullopt : Coffres::trouver(e.coffre);
        const bool unPdf = std::any_of(e.onglets.begin(), e.onglets.end(), [](const QString &o) { return QFileInfo(o).isFile(); });
        if (!c && !unPdf) { // coffre retiré depuis, et plus aucun fichier
            absents += e.onglets;
            continue;
        }
        Fenetre *f = c ? avecCoffre(c->id) : nullptr;
        if (!f)
            f = std::exchange(libre, nullptr);
        if (!f)
            f = nouvelle(size());
        absents += f->restaurer(e, c);
        f->show();
        derniere = f;
    }
    if (derniere)
        derniere->mettreDevant();
    m_accueil->rafraichir();
    annoncerAbsents(absents);
}

void Fenetre::annoncerAbsents(const QStringList &fichiers)
{
    if (fichiers.isEmpty())
        return;
    constexpr int MAX = 8;
    QString liste = fichiers.mid(0, MAX).join(QStringLiteral("\n  • "));
    if (fichiers.size() > MAX)
        liste += tr("\n  … et %1 autres").arg(fichiers.size() - MAX);
    prevenir(tr("Ces fichiers ne sont plus à leur place et n'ont pas été rouverts :\n  • %1").arg(liste));
}

void Fenetre::majTitre()
{
    QStringList t;
    if (const auto *o = affiche())
        t << QFileInfo(o->chemin()).completeBaseName();
    if (!m_coffre.id.isEmpty())
        t << m_coffre.nom;
    setWindowTitle((t << QStringLiteral("pdfCoffre")).join(QStringLiteral(" — ")));
}

// --- Liens ---

void Fenetre::suivreLien(OngletPdf *o, const PdfLien &lien)
{
    if (lien.genre == PdfLien::Interne) {
        if (lien.dest.page < 0)
            return prevenir(tr("La destination de ce lien n'existe pas dans le document."));
        o->retenir();
        o->allerADest(lien.dest);
        return;
    }
    if (lien.genre == PdfLien::Action) {
        using A = Poppler::LinkAction;
        const int page = o->vue()->pageCourante();
        int cible = -1;
        switch (lien.action) {
        case A::PageFirst: cible = 0; break;
        case A::PagePrev: cible = page - 1; break;
        case A::PageNext: cible = page + 1; break;
        case A::PageLast: cible = o->vue()->infos().nbPages() - 1; break;
        case A::HistoryBack: return o->precedent();
        case A::HistoryForward: return o->suivant();
        case A::Find: return o->ouvrirRecherche();
        case A::GoToPage: return o->saisirPage();
        default: return;
        }
        if (cible >= 0 && cible < o->vue()->infos().nbPages()) {
            o->retenir();
            o->allerA({cible, 0});
        }
        return;
    }

    const CibleLien c = analyserLien(lien.cible, o->chemin());
    switch (c.genre) {
    case CibleLien::Web:
        ouvrirAdresse(c.chemin);
        break;
    case CibleLien::Pdf: {
        PdfDest d = lien.dest;
        if (d.page < 0 && d.nom.isEmpty()) {
            d.page = c.page;
            d.nom = c.nom;
        }
        Onglets *cote = coteDuLien(o, c.chemin);
        if (d.page < 0 && d.nom.isEmpty())
            ouvrir(c.chemin, {}, cote); // sans destination : reprise à la dernière page lue
        else
            ouvrir(c.chemin, d, cote);
        break;
    }
    case CibleLien::AutreFichier:
        if (Entree::genreDe(QFileInfo(c.chemin).suffix()) == Entree::Markdown)
            ouvrirMarkdown(c.chemin, c.nom, coteDuLien(o, c.chemin));
        else
            ouvrirDehors(c.chemin, true); // un PDF peut viser n'importe quel fichier
        break;
    case CibleLien::Absent:
        prevenir(tr("Le fichier visé par ce lien est introuvable :\n%1").arg(c.chemin));
        break;
    case CibleLien::Refuse:
        prevenir(tr("Ce lien ne peut pas être ouvert :\n%1").arg(lien.cible));
        break;
    }
}

// Lien d'un markdown, une fois le fichier trouvé.
void Fenetre::suivreFichiers(OngletMarkdown *origine, const QStringList &fichiers, const QString &ancre)
{
    const QString chemin = fichiers.size() == 1 ? fichiers.first() : choisirHomonyme(fichiers);
    if (chemin.isEmpty())
        return;
    Onglets *cote = coteDuLien(origine, chemin);
    switch (Entree::genreDe(QFileInfo(chemin).suffix())) {
    case Entree::Pdf:
        if (const int page = Markdown::pageDe(ancre); page >= 0 || !ancre.isEmpty()) {
            PdfDest d;
            d.page = page;
            if (page < 0)
                d.nom = ancre;
            ouvrir(chemin, d, cote);
        } else {
            ouvrir(chemin, {}, cote); // sans page : reprise à la dernière lue
        }
        break;
    case Entree::Markdown:
        if (vraiChemin(chemin) == vraiChemin(origine->chemin()))
            origine->allerAncre(ancre);
        else
            ouvrirMarkdown(chemin, ancre, cote);
        break;
    case Entree::Epub: ouvrirDehors(chemin, false); break;
    case Entree::Djvu: ouvrirDjvu(chemin, Markdown::pageDe(ancre)); break;
    default: ouvrirDehors(chemin, true); // peut être n'importe quoi
    }
}

QString Fenetre::choisirHomonyme(const QStringList &chemins)
{
    QStringList courts;
    for (const QString &c : chemins)
        courts << m_arborescence->cheminCourt(c);
    bool oui = false;
    const QString choix = QInputDialog::getItem(this, QStringLiteral("pdfCoffre"), tr("Plusieurs fichiers du coffre portent ce nom. Lequel ouvrir ?"),
                                                courts, 0, false, &oui);
    return oui ? chemins.value(courts.indexOf(choix)) : QString();
}

// L'application habituelle, à la bonne page si l'on sait la lui demander.
void Fenetre::ouvrirDjvu(const QString &chemin, int page)
{
    if (page >= 0) {
        QProcess p;
        p.start(QStringLiteral("xdg-mime"), {QStringLiteral("query"), QStringLiteral("default"), QStringLiteral("image/vnd.djvu")});
        if (p.waitForFinished(1500))
            if (QStringList c = commandeDjvu(QString::fromUtf8(p.readAllStandardOutput()).trimmed(), chemin, page); !c.isEmpty())
                if (const QString programme = c.takeFirst(); QProcess::startDetached(programme, c))
                    return;
    }
    ouvrirDehors(chemin, false);
}

void Fenetre::prevenir(const QString &texte) { QMessageBox::information(this, QStringLiteral("pdfCoffre"), texte); }

void Fenetre::ouvrirAdresse(const QString &adresse) { QDesktopServices::openUrl(QUrl(adresse)); }

void Fenetre::ouvrirDehors(const QString &chemin, bool demander)
{
    if (demander && !confirmer(tr("Ouvrir ce fichier dans son application habituelle ?\n%1").arg(chemin), tr("Ouvrir")))
        return;
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(chemin)))
        prevenir(tr("Aucune application n'a pu ouvrir ce fichier :\n%1").arg(chemin));
}

bool Fenetre::confirmer(const QString &texte, const QString &action)
{
    QMessageBox b(QMessageBox::Warning, QStringLiteral("pdfCoffre"), texte, QMessageBox::NoButton, this);
    b.setTextFormat(Qt::PlainText);
    const auto *oui = b.addButton(action, QMessageBox::AcceptRole);
    b.setDefaultButton(b.addButton(tr("Annuler"), QMessageBox::RejectRole));
    b.exec();
    return b.clickedButton() == oui;
}

QString Fenetre::demanderCopie(const QString &nom)
{
    static QString dossier = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation); // puis le dernier choisi
    const QString c = QFileDialog::getSaveFileName(this, tr("Enregistrer une copie"), dossier + u'/' + nom);
    if (!c.isEmpty())
        dossier = QFileInfo(c).path();
    return c;
}

bool Fenetre::choisirImpression(QPrinter &p, int pages)
{
    QPrintDialog d(&p, this);
    d.setOption(QAbstractPrintDialog::PrintPageRange);
    d.setOption(QAbstractPrintDialog::PrintCurrentPage, pages > 0);
    if (pages > 0) {
        d.setMinMax(1, pages);
        d.setFromTo(1, pages);
    }
    // Pour une impression dans un fichier, Qt ne propose qu'un dossier.
    if (auto *sortie = d.findChild<QLineEdit *>(QStringLiteral("filename")); sortie && (sortie->text().isEmpty() || sortie->text().endsWith(u'/')))
        sortie->setText(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + u'/' + p.docName() + QStringLiteral(".pdf"));
    return d.exec() == QDialog::Accepted;
}

std::optional<bool> Fenetre::demanderEffacement()
{
    QMessageBox b(QMessageBox::Warning, QStringLiteral("pdfCoffre"), tr("Effacer l'historique ?"), QMessageBox::NoButton, this);
    b.setInformativeText(tr("La liste des PDF récents, les onglets fermés et la séance à reprendre seront oubliés. Les fichiers et les coffres ne sont pas touchés."));
    auto *positions = new QCheckBox(tr("Oublier aussi la dernière page lue de chaque fichier"), &b);
    b.setCheckBox(positions);
    const auto *oui = b.addButton(tr("Effacer"), QMessageBox::AcceptRole);
    b.setDefaultButton(b.addButton(tr("Annuler"), QMessageBox::RejectRole));
    b.exec();
    return b.clickedButton() == oui ? std::optional(positions->isChecked()) : std::nullopt;
}

// --- Fenêtre ---

void Fenetre::closeEvent(QCloseEvent *e)
{
    for (Onglet *o : tous())
        o->enregistrerPosition();
    const bool aRetenir = !m_fermee && !surAccueil();
    m_fermee = true; // encore visible, mais plus à compter parmi les fenêtres ouvertes
    if (aRetenir)
        Seance::instance().noterFermeture(etat());
    e->accept();
}

void Fenetre::showEvent(QShowEvent *e)
{
    m_fermee = false;
    QMainWindow::showEvent(e);
    windowHandle()->installEventFilter(this); // pour la touche Alt ; sans effet si c'est déjà fait
}

void Fenetre::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}

void Fenetre::dropEvent(QDropEvent *e)
{
    if (Onglets *c = coteDe(childAt(e->position().toPoint())))
        activer(c);
    for (const QUrl &u : e->mimeData()->urls())
        if (const auto g = Entree::genreDe(QFileInfo(u.path()).suffix()); u.isLocalFile() && (g == Entree::Pdf || g == Entree::Markdown))
            ouvrirFichier(u.toLocalFile());
}
