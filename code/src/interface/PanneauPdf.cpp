#include "PanneauPdf.h"
#include "OngletPdf.h"
#include "Bande.h"
#include "BarreRecherche.h"
#include "Icones.h"
#include "Theme.h"
#include "pdf/Guetteur.h"
#include <QDir>
#include <QFileInfo>
#include <QFocusEvent>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QScrollBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QToolButton>
#include <algorithm>
#include <utility>

namespace {
// Trait qui distingue la moitié active, comme celui de l'onglet actif.
class Trait : public Bande
{
public:
    explicit Trait(QWidget *parent) : Bande(&Couleurs::accent, parent) { setFixedHeight(Onglet::HAUT_TRAIT); }
    bool actif = false;

protected:
    void paintEvent(QPaintEvent *e) override
    {
        if (actif)
            Bande::paintEvent(e);
    }
};
} // namespace

PanneauPdf::PanneauPdf(const QString &chemin, QAction *sommaire, QWidget *parent)
    : QWidget(parent), m_chemin(chemin), m_travail(new PdfTravail(this))
{
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);
    construire(sommaire);
    message(tr("Ouverture…"));
}

PanneauPdf::~PanneauPdf()
{
    if (!m_suivi.isEmpty())
        Guetteur::instance().oublier(m_suivi);
    // Le fil s'arrête avant la destruction de la vue qui reçoit ses résultats.
    delete m_travail;
}

void PanneauPdf::appliquer(const PositionLecture &p, bool position)
{
    m_vue->definirDeuxPages(p.deuxPages);
    m_vue->definirImpaireGauche(p.impaireGauche);
    m_vue->definirContinu(p.continu);
    m_vue->definirRotation(p.rotation);
    if (p.mode == u"libre")
        m_vue->definirZoom(p.zoom);
    else
        m_vue->definirMode(p.mode == u"page" ? PdfVue::PageEntiere : p.mode == u"auto" ? PdfVue::Automatique : PdfVue::Largeur);
    if (position)
        allerA({p.page, p.decalage});
}

PositionLecture PanneauPdf::lecture() const
{
    const auto p = position();
    const auto m = m_vue->mode();
    const QString mode = m == PdfVue::Largeur       ? QStringLiteral("largeur")
                         : m == PdfVue::PageEntiere ? QStringLiteral("page")
                         : m == PdfVue::Automatique ? QStringLiteral("auto")
                                                    : QStringLiteral("libre");
    return {p.page, p.decalage, mode, m_vue->zoom(), m_vue->deuxPages(), m_vue->impaireGauche(), m_vue->continu(), m_vue->rotation(), {}, m_vue->infos().nbPages()};
}

void PanneauPdf::charger(const QString &motDePasse)
{
    if (std::exchange(m_demande, true))
        return;
    suivreFichier();
    m_motDePasse = motDePasse;
    m_travail->charger(m_chemin, motDePasse);
}

void PanneauPdf::accueillirSommaire(QWidget *sommaire, int largeur)
{
    m_partage->insertWidget(0, sommaire);
    m_partage->setStretchFactor(0, 0);
    m_partage->setStretchFactor(1, 1);
    elargirSommaire(largeur);
}

void PanneauPdf::elargirSommaire(int largeur)
{
    const int total = m_partage->width() > largeur ? m_partage->width() : largeur + 900;
    m_partage->setSizes({largeur, total - largeur});
}

void PanneauPdf::presenter(bool premier, bool seul, bool actif, bool trait)
{
    m_bSommaire->setVisible(premier);
    m_bDouble->setVisible(seul);
    m_bFermer->setVisible(!seul);
    m_trait->setVisible(!seul || trait);
    static_cast<Trait *>(m_trait)->actif = actif && !seul;
    m_trait->update();
}

// Un clic n'importe où dans cette moitié, ou la touche Tab qui y mène. Pas le
// clavier rendu à la fenêtre, après un dialogue par exemple.
bool PanneauPdf::eventFilter(QObject *o, QEvent *e)
{
    const auto tab = [e] {
        const auto r = static_cast<QFocusEvent *>(e)->reason();
        return r == Qt::TabFocusReason || r == Qt::BacktabFocusReason;
    };
    if (e->type() == QEvent::MouseButtonPress || (e->type() == QEvent::FocusIn && tab()))
        emit choisi();
    return QWidget::eventFilter(o, e);
}

void PanneauPdf::recharger()
{
    if (!m_demande)
        return;
    m_avertir = true; // la réponse est attendue
    m_travail->recharger(m_chemin, true);
}

void PanneauPdf::demanderProprietes() { m_travail->demanderProprietes(); }

void PanneauPdf::suivreFichier()
{
    if (!m_suivi.isEmpty())
        Guetteur::instance().oublier(m_suivi);
    m_suivi = m_demande ? m_chemin : QString();
    if (!m_suivi.isEmpty())
        Guetteur::instance().suivre(m_suivi);
}

void PanneauPdf::construire(QAction *sommaire)
{
    const auto bouton = [this](const QString &ic, const QString &aide) { return boutonOutil(ic, aide, this); };

    // Ligne 1 : historique et chemin.
    m_precedent = bouton("precedent", tr("Revenir en arrière dans ce PDF (Alt+Gauche)"));
    m_suivant = bouton("suivant", tr("Avancer de nouveau dans ce PDF (Alt+Droite)"));
    connect(m_precedent, &QToolButton::clicked, this, &PanneauPdf::precedent);
    connect(m_suivant, &QToolButton::clicked, this, &PanneauPdf::suivant);
    majHistorique();
    m_fil = new QLabel(this);
    m_fil->setObjectName(QStringLiteral("fil"));
    m_fil->setTextFormat(Qt::RichText);
    definirChemin(m_chemin);
    m_fil->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto *l1 = new QHBoxLayout;
    l1->setContentsMargins(10, 6, 10, 6);
    l1->setSpacing(3);
    l1->addWidget(m_precedent);
    l1->addWidget(m_suivant);
    l1->addSpacing(7);
    l1->addWidget(m_fil, 1);
    m_bFermer = bouton("fermer", tr("Fermer cette moitié"));
    connect(m_bFermer, &QToolButton::clicked, this, &PanneauPdf::fermer);
    l1->addWidget(m_bFermer);

    // Ligne 2 : sommaire, zoom, page, recherche.
    m_bSommaire = bouton("sommaire", {});
    m_bSommaire->setDefaultAction(sommaire);
    auto *moins = bouton("moins", tr("Réduire (-)"));
    auto *plus = bouton("plus", tr("Agrandir (+)"));
    m_bZoom = new QToolButton(this);
    m_bZoom->setAutoRaise(true);
    m_bZoom->setFixedHeight(30);
    m_bZoom->setToolTip(tr("Zoom, disposition et rotation des pages"));
    m_bZoom->setPopupMode(QToolButton::InstantPopup);
    m_bZoom->setFocusPolicy(Qt::NoFocus);
    auto *menu = new QMenu(m_bZoom);
    // Après la tabulation : la touche, affichée à droite (voir Fenetre::raccourcis).
    menu->addAction(tr("Largeur de la page\tW"), this, [this] { m_vue->definirMode(PdfVue::Largeur); });
    menu->addAction(tr("Page entière\tF"), this, [this] { m_vue->definirMode(PdfVue::PageEntiere); });
    menu->addAction(tr("Automatique\tA"), this, [this] { m_vue->definirMode(PdfVue::Automatique); });
    menu->addSeparator();
    auto *deux = menu->addAction(tr("Page double\tD"), this, [this](bool o) { m_vue->definirDeuxPages(o); });
    auto *impaire = menu->addAction(tr("Pages impaires à gauche\tO"), this, [this](bool o) { m_vue->definirImpaireGauche(o); });
    auto *continu = menu->addAction(tr("Défilement continu\tC"), this, [this](bool o) { m_vue->definirContinu(o); });
    for (auto *a : {deux, impaire, continu})
        a->setCheckable(true);
    connect(menu, &QMenu::aboutToShow, this, [this, deux, impaire, continu] {
        deux->setChecked(m_vue->deuxPages());
        impaire->setChecked(m_vue->impaireGauche());
        impaire->setEnabled(m_vue->deuxPages());
        continu->setChecked(m_vue->continu());
    });
    menu->addAction(tr("Tourner à gauche\tCtrl+Gauche"), this, [this] { m_vue->definirRotation(m_vue->rotation() - 1); });
    menu->addAction(tr("Tourner à droite\tCtrl+Droite"), this, [this] { m_vue->definirRotation(m_vue->rotation() + 1); });
    menu->addSeparator();
    for (const int z : {50, 75, 100, 125, 150, 200, 300, 400})
        menu->addAction(tr("%1 %").arg(z), this, [this, z] { m_vue->definirZoom(z / 100.0); });
    m_bZoom->setMenu(menu);
    m_page = new QLineEdit(this);
    m_page->setFixedHeight(28);
    m_page->setAlignment(Qt::AlignCenter);
    m_page->setToolTip(tr("Numéro imprimé, ou position dans le fichier (Ctrl+L)"));
    m_total = new QLabel(this);
    m_total->setForegroundRole(QPalette::PlaceholderText);
    m_total->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); // cède la place si la moitié est étroite
    auto *loupe = bouton("chercher", tr("Chercher dans le PDF (Ctrl+F ou /)"));
    connect(loupe, &QToolButton::clicked, this, &PanneauPdf::ouvrirRecherche);
    m_bInverser = bouton("inverser", tr("Inverser la couleur des pages : clair sur fond noir (Ctrl+I)"));
    m_bInverser->setCheckable(true);
    connect(m_bInverser, &QToolButton::clicked, &Theme::instance(), &Theme::definirPagesInversees);
    m_bDouble = bouton("double", tr("Document scindé : lire deux passages de ce PDF en même temps (V)"));
    connect(m_bDouble, &QToolButton::clicked, this, &PanneauPdf::dedoubler);
    auto *l2 = new QHBoxLayout;
    l2->setContentsMargins(10, 6, 10, 5);
    l2->setSpacing(3);
    l2->addWidget(m_bSommaire);
    l2->addSpacing(15);
    l2->addWidget(moins);
    l2->addWidget(plus);
    l2->addWidget(m_bZoom);
    l2->addSpacing(3);
    l2->addWidget(m_page);
    l2->addSpacing(3);
    l2->addWidget(m_total, 1);
    l2->addWidget(m_bInverser);
    l2->addWidget(m_bDouble);
    l2->addWidget(loupe);

    m_recherche = new BarreRecherche(tr("Chercher dans le PDF"), this);

    // Pages, et place du sommaire à leur gauche.
    m_vue = new PdfVue(m_travail, this);
    m_message = new QLabel(this);
    m_message->setAlignment(Qt::AlignCenter);
    m_message->setWordWrap(true);
    m_pile = new QStackedWidget(this);
    m_pile->addWidget(m_message);
    m_pile->addWidget(m_vue);
    m_partage = new QSplitter(this);
    m_partage->addWidget(m_pile);
    m_partage->setCollapsible(0, false);
    connect(m_partage, &QSplitter::splitterMoved, this, &PanneauPdf::sommaireElargi);

    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    m_outils = new QWidget(this);
    auto *lo = new QVBoxLayout(m_outils);
    lo->setContentsMargins(0, 0, 0, 0);
    lo->setSpacing(0);
    lo->addLayout(l1);
    lo->addLayout(l2);
    m_trait = new Trait(this);
    l->addWidget(m_trait);
    l->addWidget(m_outils);
    l->addWidget(m_recherche);
    m_filet = Bande::filet(this);
    l->addWidget(m_filet);
    l->addWidget(m_partage, 1);

    connect(moins, &QToolButton::clicked, this, [this] { m_vue->zoomer(false); });
    connect(plus, &QToolButton::clicked, this, [this] { m_vue->zoomer(true); });
    connect(m_page, &QLineEdit::returnPressed, this, [this] {
        const int p = OngletPdf::trouverPage(m_page->text(), m_vue->infos().etiquettes);
        if (p >= 0) {
            retenir();
            m_vue->allerA({p, 0});
        }
        m_page->setModified(false);
        majPage();
        m_vue->setFocus();
    });
    connect(m_page, &QLineEdit::editingFinished, this, [this] {
        m_page->setModified(false);
        majPage();
    });
    const auto inverser = [this](bool oui) {
        m_vue->definirInverse(oui);
        m_bInverser->setChecked(oui);
    };
    connect(&Theme::instance(), &Theme::pagesChangees, this, inverser);
    inverser(Theme::instance().pagesInversees());
    connect(m_vue, &PdfVue::lienActive, this, &PanneauPdf::lienActive);
    connect(m_vue, &PdfVue::lienEnFace, this, &PanneauPdf::lienEnFace);
    connect(m_vue, &PdfVue::menuDemande, this, &PanneauPdf::menuDemande);
    connect(m_vue, &PdfVue::vaSauter, this, &PanneauPdf::retenir);
    connect(m_vue, &PdfVue::zoomChange, this, &PanneauPdf::majZoom);
    connect(m_vue, &PdfVue::copieAvance, this, [this](int pages, int total) {
        if (const int p = total > 0 ? 100 * pages / total : -1; std::exchange(m_copie, p) != p)
            majFil();
    });
    connect(m_vue, &PdfVue::pageChangee, this, [this](int p) {
        majPage();
        emit pageChangee(p);
    });
    connect(m_vue->verticalScrollBar(), &QScrollBar::valueChanged, this, &PanneauPdf::defile);
    connect(m_vue, &PdfVue::zoomChange, this, &PanneauPdf::reglageChange);
    connect(m_vue, &PdfVue::rechercheChangee, this, [this](bool finie) { m_recherche->compter(m_vue->resultatCourant(), m_vue->nbResultats(), finie); });
    connect(m_recherche, &BarreRecherche::chercher, m_vue, &PdfVue::chercher);
    connect(m_recherche, &BarreRecherche::aller, m_vue, &PdfVue::resultatSuivant);
    connect(m_recherche, &BarreRecherche::fermee, this, [this] { m_vue->setFocus(); });

    connect(m_travail, &PdfTravail::charge, this, [this](const PdfInfos &infos) {
        m_charge = true;
        m_pile->setCurrentWidget(m_vue);
        m_vue->definirDocument(infos);
        majLargeurPage();
        majPage();
        majZoom();
        if (m_posEnAttente)
            m_vue->allerA(*m_posEnAttente);
        if (m_destEnAttente)
            allerADest(*m_destEnAttente);
        m_posEnAttente.reset();
        m_destEnAttente.reset();
        if (const auto passage = std::exchange(m_passageEnAttente, {}))
            passage();
        emit charge();
    });
    connect(m_travail, &PdfTravail::recharge, this, [this](const PdfInfos &infos) {
        m_vue->remplacerDocument(infos);
        majLargeurPage();
        majPage();
        majZoom();
        emit recharge();
    });
    connect(&Guetteur::instance(), &Guetteur::change, this, [this](const QString &fichier) {
        if (fichier == m_suivi)
            m_travail->recharger(m_chemin, false);
    });
    // Une compilation passe toujours par un fichier incomplet : n'en parler que
    // si cela dure.
    m_delai.setSingleShot(true);
    m_delai.setInterval(3000);
    connect(&m_delai, &QTimer::timeout, this, [this] {
        m_avertir = true;
        majFil();
    });
    connect(m_travail, &PdfTravail::verifie, this, [this](PdfTravail::Etat etat) {
        m_etat = etat;
        if (etat == PdfTravail::Lu) {
            m_delai.stop();
            m_avertir = false;
        } else if (!m_avertir && !m_delai.isActive()) {
            m_delai.start();
        }
        majFil();
    });
    connect(m_travail, &PdfTravail::echec, this, [this](const QString &texte) {
        message(texte);
        emit echec();
    });
    connect(m_travail, &PdfTravail::proprietesPretes, this, &PanneauPdf::proprietes);
    connect(m_travail, &PdfTravail::motDePasseRequis, this, &PanneauPdf::demanderMotDePasse);
    connect(m_travail, &PdfTravail::nomResolu, this, [this](const QString &, const PdfDest &d) { m_vue->allerADest(d); });

    // Sauf m_partage, qui reçoit aussi ce que le sommaire ignore.
    for (QWidget *w : findChildren<QWidget *>())
        if (w != m_partage)
            w->installEventFilter(this);
}

void PanneauPdf::definirChemin(const QString &chemin)
{
    m_chemin = chemin;
    suivreFichier();
    if (m_demande)
        m_travail->recharger(chemin, false); // le même, ailleurs : à jour
    majFil();
}

void PanneauPdf::majFil()
{
    QString remarque;
    if (m_avertir && m_etat != PdfTravail::Lu)
        remarque = m_etat == PdfTravail::Absent       ? tr("fichier absent, dernière version affichée")
                   : m_etat == PdfTravail::Incomplet  ? tr("fichier incomplet, version précédente affichée")
                   : m_etat == PdfTravail::Verrouille ? tr("nouveau fichier protégé, version précédente affichée")
                                                      : tr("nouveau fichier illisible, version précédente affichée");
    if (m_copie >= 0)
        remarque = tr("copie du texte : %1 %").arg(m_copie);
    m_fil->setText(Onglet::texteFil(m_chemin, remarque));
    m_fil->setToolTip(m_chemin.toHtmlEscaped());
}

void PanneauPdf::message(const QString &texte)
{
    m_message->setText(texte);
    m_pile->setCurrentWidget(m_message);
}

void PanneauPdf::demanderMotDePasse(bool dejaEssaye)
{
    message(tr("Ce PDF est protégé par un mot de passe."));
    auto *d = new QInputDialog(this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(tr("Mot de passe"));
    d->setLabelText((dejaEssaye ? tr("Mot de passe incorrect. Nouvel essai pour « %1 » :") : tr("Mot de passe de « %1 » :"))
                        .arg(QFileInfo(m_chemin).fileName()));
    d->setTextEchoMode(QLineEdit::Password);
    connect(d, &QInputDialog::textValueSelected, this, [this](const QString &t) {
        m_motDePasse = t;
        m_travail->charger(m_chemin, t);
    });
    d->open();
}

void PanneauPdf::allerADest(const PdfDest &d)
{
    if (!m_charge) {
        m_posEnAttente.reset();
        m_destEnAttente = d;
    } else if (d.page >= 0) {
        m_vue->allerADest(d);
    } else if (!d.nom.isEmpty()) {
        m_travail->resoudre(d.nom);
    }
}

void PanneauPdf::allerA(const PdfVue::Position &p)
{
    if (m_charge) {
        m_vue->allerA(p);
    } else {
        m_destEnAttente.reset();
        m_posEnAttente = p;
    }
}

PdfVue::Position PanneauPdf::position() const
{
    return m_charge ? m_vue->position() : m_posEnAttente.value_or(PdfVue::Position{});
}

void PanneauPdf::retenir()
{
    if (!m_charge)
        return;
    m_avant.append(m_vue->position());
    if (m_avant.size() > 200)
        m_avant.removeFirst();
    m_apres.clear();
    majHistorique();
}

void PanneauPdf::precedent()
{
    if (!m_charge || m_avant.isEmpty())
        return;
    m_apres.append(m_vue->position());
    m_vue->allerA(m_avant.takeLast());
    majHistorique();
}

void PanneauPdf::suivant()
{
    if (!m_charge || m_apres.isEmpty())
        return;
    m_avant.append(m_vue->position());
    m_vue->allerA(m_apres.takeLast());
    majHistorique();
}

void PanneauPdf::majHistorique()
{
    m_precedent->setEnabled(!m_avant.isEmpty());
    m_suivant->setEnabled(!m_apres.isEmpty());
}

void PanneauPdf::ouvrirRecherche() { m_recherche->ouvrir(m_vue->nbResultats() == 0); }
bool PanneauPdf::fermerRecherche() { return m_recherche->fermer(); }

void PanneauPdf::resultat(bool avant)
{
    if (m_recherche->isHidden())
        ouvrirRecherche();
    else
        m_vue->resultatSuivant(avant);
}

void PanneauPdf::montrerPassage(const QString &recherche, const QStringList &termes, int page)
{
    const auto montrer = [=, this] {
        m_recherche->montrer(recherche);
        m_vue->chercherPassage(termes, page);
    };
    retenir();
    PdfDest d;
    d.page = page;
    allerADest(d);
    if (m_charge)
        montrer();
    else
        m_passageEnAttente = montrer;
}

void PanneauPdf::masquerOutils(bool oui)
{
    m_outils->setHidden(oui);
    m_filet->setHidden(oui);
}

void PanneauPdf::saisirPage()
{
    m_outils->show(); // masqués en plein écran
    m_page->setFocus();
    m_page->selectAll();
}

// Assez large pour le plus long numéro du document, qui ne la fait pas bouger.
void PanneauPdf::majLargeurPage()
{
    QString long_ = QStringLiteral("00");
    for (const QString &e : m_vue->infos().etiquettes)
        if (e.size() > long_.size())
            long_ = e;
    m_page->setFixedWidth(std::clamp(m_page->fontMetrics().horizontalAdvance(long_) + 22, 38, 110));
}

void PanneauPdf::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::PaletteChange && m_fil)
        majFil(); // ses couleurs sont dans le texte
}

void PanneauPdf::majPage()
{
    const int p = m_vue->pageCourante();
    if (!(m_page->hasFocus() && m_page->isModified()))
        m_page->setText(m_vue->infos().etiquettes.value(p));
    m_total->setText(tr("(%1 de %2)").arg(p + 1).arg(m_vue->infos().nbPages()));
}

void PanneauPdf::majZoom() { m_bZoom->setText(tr("%1 %").arg(qRound(m_vue->zoom() * 100))); }
