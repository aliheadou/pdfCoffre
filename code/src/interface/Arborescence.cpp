#include "Arborescence.h"
#include "Bande.h"
#include "Icones.h"
#include "ListeArbre.h"
#include "reglages/Fichier.h"
#include <QActionGroup>
#include <QClipboard>
#include <QCollator>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <algorithm>
#include <optional>
#include <utility>

namespace {
constexpr int MAX_TROUVES = 500;
constexpr int DELAI = 700; // ms avant de retirer un fichier disparu
constexpr int PEU = 200;   // éléments insérés un par un, sans tout retrier
enum { RoleChemin = Qt::UserRole, RoleRang, RolePassage, RoleSuite }; // des trois derniers : rang du fichier et du passage dans m_passages ; suite à demander
enum Page { Vide, Arbre, Trouves };

const QCollator &ordre()
{
    static const QCollator c = [] {
        QCollator x(QLocale(QLocale::French));
        x.setNumericMode(true); // « chapitre 2 » avant « chapitre 10 »
        x.setCaseSensitivity(Qt::CaseInsensitive);
        return x;
    }();
    return c;
}

void etiqueter(QTreeWidgetItem *i, const Entree &e)
{
    i->setText(0, e.nom);
    i->setText(1, e.type);
    i->setToolTip(0, e.chemin.toHtmlEscaped());
    i->setData(0, RoleChemin, e.chemin);
    if (e.genre != Entree::Dossier) {
        i->setData(0, ListeArbre::RoleFichier, e.chemin);
        i->setData(0, ListeArbre::RolePdf, e.genre == Entree::Pdf);
        i->setData(0, ListeArbre::RoleVersion, e.modifie);
    }
}
} // namespace

class Arborescence::Element : public QTreeWidgetItem
{
public:
    Element(const Arborescence *a, QString racineDuCoffre) : panneau(a), racine(std::move(racineDuCoffre)) {}
    bool operator<(const QTreeWidgetItem &autre) const override
    {
        return panneau->avant(entree, static_cast<const Element &>(autre).entree);
    }
    const Arborescence *panneau;
    Entree entree;
    QString racine; // dossier du coffre dont il dépend
    bool absent = false;
    int ticket = 0; // dernière lecture demandée
    bool proposer = false; // s'il est toujours absent, proposer de le relocaliser

    // Mise à jour en direct d'un dossier.
    bool enLecture = false, enDirect = false; // lecture en cours, et sa raison
    bool encore = false;                      // à relire dès qu'elle finit
    bool rappel = false;                      // relecture prévue pour les disparus
    Repere repere, situation, ancetre;        // les deux derniers : dossiers du coffre seulement
    Sondes sondes;
    QSet<QString> changes; // sous-dossiers à sonder de nouveau
    QHash<QString, QDeadlineTimer> disparus;
};

Arborescence::Arborescence(QWidget *parent) : QWidget(parent), m_explorateur(new Explorateur(this)), m_textes(new Textes(this))
{
    m_filtre = new QLineEdit(this);
    m_filtre->addAction(icone("chercher"), QLineEdit::LeadingPosition);
    m_filtre->setTextMargins(-3, 0, 0, 0);
    m_filtre->setClearButtonEnabled(true);
    const auto choix = [this](const QString &texte, const QString &aide, Recherche ou) {
        auto *b = new QToolButton(this);
        b->setText(texte);
        b->setToolTip(aide);
        b->setCheckable(true);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setFixedHeight(26);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(b, &QToolButton::clicked, this, [this, ou] {
            chercherDans(ou);
            m_filtre->setFocus();
        });
        return b;
    };
    m_bNoms = choix(tr("Noms"), tr("Cherche dans les noms de fichiers de tout le coffre (Ctrl+Maj+F)"), Noms);
    m_bTextes = choix(tr("Textes"), tr("Cherche dans le texte des PDF et des markdown de tout le coffre (Ctrl+Alt+F)"), DansLesTextes);
    m_lecture = new QLabel(this);
    m_lecture->setContentsMargins(14, 0, 8, 4);
    m_lecture->setForegroundRole(QPalette::PlaceholderText);
    m_lecture->setToolTip(tr("Chaque fichier est lu une fois, puis seulement s'il change."));
    m_lecture->hide();
    m_bTri = boutonOutil("trier", tr("Tri et affichage"), this);
    m_bTri->setPopupMode(QToolButton::InstantPopup);
    m_bReplier = boutonOutil("replier", tr("Tout replier"), this);
    connect(m_bReplier, &QToolButton::clicked, this, &Arborescence::toutReplier);

    auto *menu = new QMenu(m_bTri);
    auto *groupe = new QActionGroup(menu);
    for (const auto &[t, texte] : {std::pair{Coffre::NomCroissant, tr("Nom (A à Z)")}, {Coffre::NomDecroissant, tr("Nom (Z à A)")},
                                   {Coffre::Recents, tr("Modifiés récemment d'abord")}, {Coffre::Anciens, tr("Plus anciens d'abord")}}) {
        auto *a = menu->addAction(texte, this, [this, t = t] {
            m_coffre.tri = t;
            for (Element *e : std::as_const(m_dossiers))
                trier(e);
            if (!m_resultats.isEmpty())
                montrerTrouves();
            emit affichageChange(m_coffre.tri, m_coffre.toutAfficher);
        });
        a->setCheckable(true);
        a->setData(int(t));
        groupe->addAction(a);
    }
    menu->addSeparator();
    auto *tout = menu->addAction(tr("Tout afficher"), this, [this](bool o) {
        m_coffre.toutAfficher = o;
        for (Element *e : std::as_const(m_dossiers))
            if (e->isExpanded() || !e->parent())
                demander(e);
        m_relire = true;
        if (!m_filtre->text().isEmpty())
            filtrer();
        emit affichageChange(m_coffre.tri, o);
    });
    tout->setCheckable(true);
    tout->setToolTip(tr("Montre aussi les autres fichiers et les dossiers sans PDF, markdown, EPUB ni DjVu"));
    menu->setToolTipsVisible(true);
    connect(menu, &QMenu::aboutToShow, this, [this, groupe, tout] {
        for (auto *a : groupe->actions())
            a->setChecked(a->data().toInt() == int(m_coffre.tri));
        tout->setChecked(m_coffre.toutAfficher);
    });
    m_bTri->setMenu(menu);

    m_arbre = new ListeArbre(ListeArbre::Fichiers, this);
    m_arbre->setExpandsOnDoubleClick(false);
    m_trouves = new ListeArbre(ListeArbre::Fichiers, this);
    m_trouves->setRootIsDecorated(false);
    m_bilan = new QLabel(this);
    m_bilan->setContentsMargins(14, 2, 8, 2);
    m_bilan->setForegroundRole(QPalette::PlaceholderText);
    m_bilan->setWordWrap(true);
    auto *trouves = new QWidget(this);
    auto *lt = new QVBoxLayout(trouves);
    lt->setContentsMargins(0, 0, 0, 0);
    lt->setSpacing(0);
    lt->addWidget(m_bilan);
    lt->addWidget(m_trouves, 1);

    auto *vide = new QWidget(this);
    auto *lv = new QVBoxLayout(vide);
    auto *texte = new QLabel(tr("Aucun coffre ouvert.\n\nUn coffre réunit des dossiers de PDF, sans rien y déplacer ni y écrire."), vide);
    texte->setWordWrap(true);
    texte->setAlignment(Qt::AlignCenter);
    auto *creer = new QPushButton(tr("Nouveau coffre…"), vide);
    connect(creer, &QPushButton::clicked, this, &Arborescence::nouveauCoffre);
    lv->addStretch(1);
    lv->addWidget(texte);
    lv->addWidget(creer, 0, Qt::AlignCenter);
    lv->addStretch(2);

    m_pile = new QStackedWidget(this);
    m_pile->addWidget(vide);
    m_pile->addWidget(m_arbre);
    m_pile->addWidget(trouves);

    m_bCoffre = new QToolButton(this);
    m_bCoffre->setIcon(icone("coffres", true));
    m_bCoffre->setIconSize({28, 18}); // avec un espace de chaque côté
    m_bCoffre->setFixedHeight(30);
    QFont titre = m_bCoffre->font();
    titre.setWeight(QFont::Medium);
    m_bCoffre->setFont(titre);
    m_bCoffre->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_bCoffre->setAutoRaise(true);
    m_bCoffre->setPopupMode(QToolButton::InstantPopup);
    m_bCoffre->setToolTip(tr("Changer de coffre"));
    m_bCoffre->setFocusPolicy(Qt::NoFocus);

    auto *haut = new QHBoxLayout;
    haut->setContentsMargins(8, 7, 8, 7);
    haut->setSpacing(2);
    haut->addWidget(m_filtre, 1);
    haut->addWidget(m_bTri);
    haut->addWidget(m_bReplier);
    auto *ou = new QHBoxLayout;
    ou->setContentsMargins(8, 0, 8, 6);
    ou->setSpacing(4);
    ou->addWidget(m_bNoms);
    ou->addWidget(m_bTextes);
    auto *bas = new QHBoxLayout;
    bas->setContentsMargins(4, 9, 12, 9);
    m_bActualiser = boutonOutil("actualiser", tr("Actualiser : relit les dossiers du coffre et annonce les changements (F5)"), this);
    connect(m_bActualiser, &QToolButton::clicked, this, &Arborescence::actualiser);
    bas->addWidget(m_bCoffre);
    bas->addStretch(1);
    bas->addWidget(m_bActualiser);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    l->addLayout(haut);
    l->addLayout(ou);
    l->addWidget(m_lecture);
    l->addWidget(m_pile, 1);
    l->addWidget(Bande::filet(this));
    l->addLayout(bas);

    connect(m_explorateur, &Explorateur::contenu, this, &Arborescence::recevoir);
    connect(m_explorateur, &Explorateur::inventaire, this, [this](int numero, const Inventaire &i) {
        if (numero != m_inventaire)
            return;
        if (!m_connu) { // premier état du coffre
            m_connu = i;
            if (m_actualisation) {
                m_actualisation = false;
                actualiser();
            }
            return;
        }
        m_actualisation = false;
        m_bActualiser->setEnabled(true);
        m_nouveau = i;
        emit changements(Changements::entre(*m_connu, i));
    });
    connect(m_explorateur, &Explorateur::resultats, this, [this](int numero, const QVector<Entree> &nouveaux, bool fini) {
        if (numero != m_numero)
            return;
        m_resultats += nouveaux;
        m_fini = fini;
        montrerTrouves();
    });
    connect(m_textes, &Textes::resultats, this, &Arborescence::recevoirTextes);
    connect(m_textes, &Textes::suite, this, [this](int numero, const QString &fichier, int debut, const QVector<Passage> &p) {
        for (FichierTrouve &f : m_passages.trouves)
            if (numero == m_repondu && f.fichier.chemin == fichier && f.passages.size() == debut) {
                f.passages += p;
                montrerPassages();
            }
    });
    connect(m_textes, &Textes::avancement, this, [this](int lus, int total) {
        m_lecture->setText(tr("Lecture des textes : %1 sur %2").arg(lus).arg(total));
        m_lecture->setVisible(m_ou == DansLesTextes && lus < total);
    });
    connect(m_arbre, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem *i) {
        demander(static_cast<Element *>(i));
        if (i->childCount()) // ses sous-dossiers restés dépliés n'étaient plus suivis
            for (Element *e : m_dossiers.values())
                if (!e->repere.inode && !e->enLecture && suivi(e))
                    demander(e);
        emit depliageChange();
    });
    connect(m_arbre, &QTreeWidget::itemCollapsed, this, [this] {
        m_surveillance.start();
        emit depliageChange();
    });
    connect(m_explorateur, &Explorateur::situe, this, &Arborescence::situer);
    m_surveillance.setSingleShot(true);
    m_surveillance.setInterval(0);
    connect(&m_surveillance, &QTimer::timeout, this, &Arborescence::surveiller);
    for (auto *a : {m_arbre, m_trouves}) {
        a->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(a, &QWidget::customContextMenuRequested, this, [this, a](const QPoint &p) { menuElement(a, p); });
        connect(a, &QTreeWidget::itemClicked, this, &Arborescence::activer);
        for (const auto t : {Qt::Key_Return, Qt::Key_Enter})
            connect(new QShortcut(t, a, nullptr, nullptr, Qt::WidgetShortcut), &QShortcut::activated, this, [this, a] {
                if (auto *i = a->currentItem())
                    activer(i);
            });
    }

    m_frappe.setSingleShot(true);
    m_frappe.setInterval(150);
    connect(&m_frappe, &QTimer::timeout, this, &Arborescence::filtrer);
    connect(m_filtre, &QLineEdit::textChanged, this, [this](const QString &t) {
        if (t.trimmed().isEmpty())
            filtrer();
        else
            m_frappe.start();
    });
    for (const auto t : {Qt::Key_Return, Qt::Key_Enter})
        connect(new QShortcut(t, m_filtre, nullptr, nullptr, Qt::WidgetShortcut), &QShortcut::activated, this, [this] {
            if (m_pile->currentIndex() == Trouves && !m_frappe.isActive() && m_trouves->topLevelItemCount())
                activer(m_trouves->topLevelItem(0));
        });
    connect(new QShortcut(Qt::Key_Down, m_filtre, nullptr, nullptr, Qt::WidgetShortcut), &QShortcut::activated, this, [this] {
        auto *a = m_pile->currentIndex() == Trouves ? m_trouves : m_arbre;
        a->setFocus();
        if (!a->currentItem())
            a->setCurrentItem(a->topLevelItem(0));
    });
    chercherDans(Noms);
    definirCoffre({});
}

Arborescence::~Arborescence()
{
    if (m_veille)
        Veilleur::instance().suivre(this, {}, {});
    delete m_explorateur; // avant les éléments qui reçoivent leurs résultats
    delete m_textes;
}

void Arborescence::definirCoffre(const Coffre &c)
{
    m_coffre = c;
    const bool ouvert = !c.id.isEmpty();
    renommer(ouvert ? c.nom : tr("Coffres"));
    for (QWidget *w : std::initializer_list<QWidget *>{m_filtre, m_bTri, m_bReplier, m_bActualiser, m_bNoms, m_bTextes})
        w->setEnabled(ouvert);
    m_choisi.clear();
    m_filtre->clear();
    m_textes->definirRacines(c.dossiers);
    m_lecture->hide();
    m_ou = Noms;
    chercherDans(Noms);
    relire();
    m_pile->setCurrentIndex(ouvert ? Arbre : Vide);
}

void Arborescence::renommer(const QString &nom)
{
    if (!m_coffre.id.isEmpty())
        m_coffre.nom = nom;
    m_bCoffre->setText(QString(nom).replace(QLatin1Char('&'), QStringLiteral("&&")));
}

void Arborescence::relire()
{
    m_explorateur->abandonner();
    ++m_numero;
    m_relire = true;
    m_connu.reset();
    m_actualisation = false;
    m_explorateur->inventorier(++m_inventaire, m_coffre.dossiers);
    m_aReveler.clear();
    m_aDeplier.clear();
    m_dossiers.clear();
    m_arbre->clear();
    const QStringList noms = Coffres::nomsDistincts(m_coffre.dossiers);
    for (int i = 0; i < m_coffre.dossiers.size(); ++i) {
        const QString &d = m_coffre.dossiers[i];
        auto *e = new Element(this, d);
        e->entree = {Entree::Dossier, d, noms[i], {}, 0};
        etiqueter(e, e->entree);
        e->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
        m_arbre->addTopLevelItem(e);
        m_dossiers.insert(cle(d, d), e);
        demander(e);
        m_explorateur->situer(d);
    }
    m_surveillance.start();
    if (m_coffre.dossiers.size() == 1)
        m_arbre->topLevelItem(0)->setExpanded(true);
}

void Arborescence::actualiser()
{
    if (m_coffre.id.isEmpty() || m_actualisation)
        return;
    m_actualisation = true;
    m_bActualiser->setEnabled(false);
    if (m_connu) // sinon le premier état est encore en cours de lecture
        m_explorateur->inventorier(++m_inventaire, m_coffre.dossiers);
}

void Arborescence::appliquerActualisation()
{
    m_connu = m_nouveau;
    for (Element *e : std::as_const(m_dossiers))
        if (e->isExpanded() || !e->parent())
            demander(e);
    m_relire = m_relireTextes = true;
    if (!m_filtre->text().trimmed().isEmpty())
        filtrer();
}

QString Arborescence::cheminCourt(const QString &chemin) const
{
    const QStringList noms = Coffres::nomsDistincts(m_coffre.dossiers);
    for (int n = 0; n < noms.size(); ++n) {
        const QString &d = m_coffre.dossiers[n];
        if (chemin == d || chemin.startsWith(d + QLatin1Char('/')))
            return noms[n] + chemin.mid(d.size());
    }
    return chemin;
}

// enDirect : après un changement sur le disque. Attend la fin d'une lecture en
// cours, et ne sonde que les sous-dossiers qui ont changé.
void Arborescence::demander(Element *e, bool enDirect)
{
    if (e->entree.genre != Entree::Dossier)
        return;
    if (enDirect && e->enLecture) {
        e->encore = true;
        return;
    }
    Sondes connues;
    if (enDirect) {
        connues = e->sondes;
        for (const QString &c : std::as_const(e->changes))
            connues.remove(c);
    }
    e->changes.clear();
    e->encore = false;
    e->enLecture = true;
    e->enDirect = enDirect;
    m_explorateur->lister(e->ticket = ++m_ticket, e->racine, e->entree.chemin, m_coffre.toutAfficher, connues);
}

void Arborescence::oublier(Element *e)
{
    for (int i = 0; i < e->childCount(); ++i)
        oublier(static_cast<Element *>(e->child(i)));
    if (e->entree.genre == Entree::Dossier)
        m_dossiers.remove(cle(e->racine, e->entree.chemin));
}

// Met à jour un dossier en ne touchant qu'à ce qui a changé : ce qui y est
// déplié ou sélectionné le reste, et les lignes visibles ne bougent pas.
void Arborescence::recevoir(int numero, const QString &racine, const QString &dossier, const QVector<Entree> &entrees, Explorateur::Etat etat, const Releve &releve)
{
    Element *e = m_dossiers.value(cle(racine, dossier));
    if (!e || e->ticket != numero)
        return;
    const bool fini = etat != Explorateur::Partiel, enDirect = e->enDirect;
    if (fini) {
        e->enLecture = false;
        e->repere = releve.ici;
        e->sondes = releve.sondes;
        m_surveillance.start();
        if (e->encore)
            demander(e, true);
    }
    if (enDirect && etat == Explorateur::Introuvable) {
        if (e->parent())
            return; // la lecture du dossier qui le contient le retirera
        if (!e->absent && patienter(e, dossier)) {
            rappeler(e);
            return;
        }
        for (Element *x : std::as_const(m_dossiers)) // à redéplier s'il revient
            if (x->racine == racine && x->parent() && x->isExpanded())
                m_aDeplier.insert(cle(racine, x->entree.chemin));
    }
    e->absent = etat == Explorateur::Introuvable || etat == Explorateur::Illisible;
    if (!e->parent()) {
        QFont f = m_arbre->font();
        f.setItalic(e->absent);
        e->setFont(0, f);
        e->setData(0, ListeArbre::RoleOpacite, e->absent ? QVariant(0.45f) : QVariant());
        e->setText(1, etat == Explorateur::Introuvable ? tr("absent") : etat == Explorateur::Illisible ? tr("illisible") : QString());
        e->setToolTip(0, (etat == Explorateur::Introuvable ? tr("%1\nDossier introuvable. Cliquer pour indiquer où il se trouve maintenant.")
                          : etat == Explorateur::Illisible ? tr("%1\nLa lecture de ce dossier n'est pas autorisée.")
                                                           : QStringLiteral("%1"))
                             .arg(dossier)
                             .toHtmlEscaped()
                             .replace(QLatin1Char('\n'), QStringLiteral("<br>")));
    }

    // Ce qui a changé.
    QHash<QString, Element *> anciens;
    Element *mention = nullptr; // « vide »
    for (int i = 0; i < e->childCount(); ++i) {
        auto *x = static_cast<Element *>(e->child(i));
        if (x->entree.chemin.isEmpty())
            mention = x;
        else
            anciens.insert(x->entree.chemin, x);
    }
    const bool parDate = m_coffre.tri == Coffre::Recents || m_coffre.tri == Coffre::Anciens;
    bool reclasser = false;
    QVector<Element *> nouveaux;
    QSet<Element *> retires;
    for (const Entree &n : entrees) {
        Element *x = anciens.take(n.chemin);
        if (x && (x->entree.genre == Entree::Dossier) != (n.genre == Entree::Dossier)) {
            oublier(x);
            retires.insert(x);
            x = nullptr;
        }
        if (x) {
            reclasser |= parDate && x->entree.modifie != n.modifie;
            if (n.genre != Entree::Dossier && x->entree.modifie != n.modifie)
                x->setData(0, ListeArbre::RoleVersion, n.modifie);
            x->entree = n;
            const bool revenu = std::exchange(x->absent, false) || !x->repere.inode; // il avait disparu
            if (revenu && !x->enLecture && suivi(x))
                demander(x, true);
            continue;
        }
        x = new Element(this, racine);
        x->entree = n;
        etiqueter(x, n);
        nouveaux << x;
        if (n.genre == Entree::Dossier) {
            x->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
            m_dossiers.insert(cle(racine, n.chemin), x);
        }
    }
    auto *courant = static_cast<Element *>(m_arbre->currentItem());
    Element *renomme = nullptr; // nouveau nom de l'élément sélectionné
    if (fini) {
        const auto encoreLa = std::exchange(e->disparus, {});
        bool attendre = false;
        for (Element *x : std::as_const(anciens)) {
            if (enDirect && !e->absent) {
                // Renommé : même genre, même date et même taille, sous un autre nom.
                const auto n = std::find_if(nouveaux.cbegin(), nouveaux.cend(), [x](const Element *y) {
                    return y->entree.genre == x->entree.genre && y->entree.modifie == x->entree.modifie && y->entree.taille == x->entree.taille;
                });
                if (n != nouveaux.cend()) {
                    if (x == courant)
                        renomme = *n;
                    if (x->entree.genre == Entree::Dossier)
                        for (const Element *y : std::as_const(m_dossiers))
                            if (y->isExpanded() && (y == x || y->entree.chemin.startsWith(x->entree.chemin + QLatin1Char('/'))) && y->racine == racine)
                                m_aDeplier.insert(cle(racine, (*n)->entree.chemin + y->entree.chemin.mid(x->entree.chemin.size())));
                } else {
                    if (const auto d = encoreLa.constFind(x->entree.chemin); d != encoreLa.constEnd())
                        e->disparus.insert(x->entree.chemin, *d);
                    if (patienter(e, x->entree.chemin)) {
                        attendre = true;
                        continue;
                    }
                    e->disparus.remove(x->entree.chemin);
                }
            }
            oublier(x);
            retires.insert(x);
        }
        if (attendre)
            rappeler(e);
    }

    const auto retire = [&](QTreeWidgetItem *i) {
        for (; i; i = i->parent())
            if (retires.contains(static_cast<Element *>(i)))
                return true;
        return false;
    };
    // La première ligne visible qui reste sert d'ancre. En haut de la liste, on y reste.
    QScrollBar *barre = m_arbre->verticalScrollBar();
    QTreeWidgetItem *ancre = nullptr;
    if (barre->value() > 0 && (reclasser || !nouveaux.isEmpty() || !retires.isEmpty()))
        for (ancre = m_arbre->itemAt(0, 0); ancre && retire(ancre);)
            ancre = m_arbre->itemBelow(ancre);
    const int hauteur = ancre ? m_arbre->visualItemRect(ancre).top() : 0;
    const bool suivre = m_arbre->hasAutoScroll();
    if (enDirect)
        m_arbre->setAutoScroll(false);

    if (courant && retire(courant)) // sinon Qt sélectionnerait le voisin
        m_arbre->setCurrentItem(nullptr);
    qDeleteAll(retires);
    if (mention && !nouveaux.isEmpty()) {
        delete mention;
        mention = nullptr;
    }
    inserer(e, nouveaux, reclasser);
    if (fini) {
        const bool vide = !e->absent && e->childCount() == (mention ? 1 : 0);
        if (vide && !mention) {
            mention = new Element(this, racine);
            mention->setFlags(Qt::NoItemFlags);
            e->addChild(mention);
        } else if (!vide && mention) {
            delete mention;
            mention = nullptr;
        }
        if (mention)
            mention->setText(0, m_coffre.toutAfficher ? tr("vide") : tr("aucun document"));
    }
    e->setChildIndicatorPolicy(e->absent ? QTreeWidgetItem::DontShowIndicator : QTreeWidgetItem::ShowIndicator);

    if (!m_aDeplier.isEmpty())
        for (auto *x : std::as_const(nouveaux))
            if (m_aDeplier.remove(cle(racine, x->entree.chemin)))
                x->setExpanded(true);
    if (renomme)
        m_arbre->setCurrentItem(renomme);
    if (e->isExpanded() && !m_arbre->currentItem()) // sélectionner déplierait un dossier replié
        for (auto *x : std::as_const(nouveaux))
            if (x->entree.chemin == m_designe)
                m_arbre->setCurrentItem(x);
    if (ancre) {
        const QRect r = m_arbre->visualItemRect(ancre); // met d'abord la liste à jour
        const int ecart = r.top() - hauteur;
        if (r.height() > 0)
            barre->setValue(barre->value() + (m_arbre->verticalScrollMode() == QAbstractItemView::ScrollPerItem ? ecart / r.height() : ecart));
    }
    m_arbre->setAutoScroll(suivre);

    if (!m_aReveler.isEmpty())
        poursuivreRevelation(fini ? dossier : QString());
    // Après cette fonction : la réponse peut remplacer toute l'arborescence.
    if (std::exchange(e->proposer, false) && etat == Explorateur::Introuvable)
        QTimer::singleShot(0, this, [this, dossier] { emit relocaliser(dossier); });
}

// Les éléments déjà présents sont dans l'ordre, sauf s'il faut les reclasser.
void Arborescence::inserer(Element *e, const QVector<Element *> &nouveaux, bool reclasser)
{
    if (reclasser || e->childCount() == 0 || nouveaux.size() > PEU) {
        e->addChildren(QList<QTreeWidgetItem *>(nouveaux.begin(), nouveaux.end()));
        if (reclasser || !nouveaux.isEmpty())
            trier(e);
        return;
    }
    for (Element *x : nouveaux) {
        int debut = 0, fin = e->childCount();
        while (debut < fin) {
            const int m = (debut + fin) / 2;
            if (avant(static_cast<Element *>(e->child(m))->entree, x->entree))
                debut = m + 1;
            else
                fin = m;
        }
        e->insertChild(debut, x);
    }
}

bool Arborescence::avant(const Entree &a, const Entree &b) const
{
    const bool da = a.genre == Entree::Dossier, db = b.genre == Entree::Dossier;
    if (da != db)
        return da; // les dossiers d'abord
    if (m_coffre.tri == Coffre::Recents && a.modifie != b.modifie)
        return a.modifie > b.modifie;
    if (m_coffre.tri == Coffre::Anciens && a.modifie != b.modifie)
        return a.modifie < b.modifie;
    int c = ordre().compare(a.nom, b.nom);
    if (c == 0)
        c = a.chemin.compare(b.chemin);
    return m_coffre.tri == Coffre::NomDecroissant ? c > 0 : c < 0;
}

void Arborescence::trier(Element *e) { e->sortChildren(0, Qt::AscendingOrder); }

void Arborescence::activer(QTreeWidgetItem *i)
{
    if (!(i->flags() & Qt::ItemIsEnabled))
        return;
    if (i->treeWidget() == m_trouves) {
        const QString chemin = i->data(0, RoleChemin).toString();
        if (chemin.isEmpty())
            return i->setExpanded(!i->isExpanded());
        if (i->data(0, RoleSuite).isValid())
            return m_textes->demanderSuite(m_repondu, chemin, i->data(0, RoleSuite).toInt());
        m_choisi = chemin;
        if (const Passage *p = passage(i))
            emit passageChoisi(chemin, m_filtre->text().trimmed(), *p, false);
        else
            emit fichierChoisi(chemin);
        return;
    }
    m_aReveler.clear();
    auto *e = static_cast<Element *>(i);
    if (e->absent) {
        e->proposer = true;
        demander(e); // le disque est peut-être rebranché
    }
    else if (e->entree.genre == Entree::Dossier)
        e->setExpanded(!e->isExpanded());
    else
        emit fichierChoisi(e->entree.chemin);
}

void Arborescence::designer(const QString &fichier)
{
    m_designe = fichier;
    if (fichier.isEmpty())
        return;
    const QString dossier = QFileInfo(fichier).path();
    for (auto i = m_dossiers.constBegin(); i != m_dossiers.constEnd(); ++i) {
        if (i.value()->entree.chemin != dossier || !i.value()->isExpanded())
            continue;
        for (int k = 0; k < i.value()->childCount(); ++k)
            if (static_cast<Element *>(i.value()->child(k))->entree.chemin == fichier) {
                m_arbre->setCurrentItem(i.value()->child(k));
                return;
            }
    }
    m_arbre->setCurrentItem(nullptr);
}

void Arborescence::reveler(const QString &fichier)
{
    m_aReveler = fichier;
    poursuivreRevelation();
}

// Déplie un niveau après l'autre ; chaque niveau attend la lecture du précédent.
// dossierComplet : dossier dont la lecture vient de se terminer.
void Arborescence::poursuivreRevelation(const QString &dossierComplet)
{
    const auto racine = std::find_if(m_coffre.dossiers.constBegin(), m_coffre.dossiers.constEnd(),
                                     [this](const QString &d) { return m_aReveler.startsWith(d + QLatin1Char('/')); });
    if (racine == m_coffre.dossiers.constEnd()) {
        m_aReveler.clear();
        return;
    }
    Element *e = m_dossiers.value(cle(*racine, *racine));
    while (e) {
        e->setExpanded(true);
        const QString ici = e->entree.chemin;
        const qsizetype fin = m_aReveler.indexOf(QLatin1Char('/'), ici.size() + 1);
        const QString suivant = fin < 0 ? m_aReveler : m_aReveler.left(fin);
        Element *x = nullptr;
        for (int k = 0; k < e->childCount() && !x; ++k)
            if (static_cast<Element *>(e->child(k))->entree.chemin == suivant)
                x = static_cast<Element *>(e->child(k));
        if (x && fin < 0) {
            m_aReveler.clear();
            m_arbre->setCurrentItem(x);
            m_arbre->scrollToItem(x, QAbstractItemView::PositionAtCenter);
            return;
        }
        if (!x && ici == dossierComplet) // lu en entier, et il n'y est plus
            m_aReveler.clear();
        e = x;
    }
}

void Arborescence::toutReplier()
{
    m_aReveler.clear();
    m_aDeplier.clear();
    m_arbre->collapseAll();
}

QStringList Arborescence::deplies() const
{
    QStringList r(m_aDeplier.begin(), m_aDeplier.end()); // pas encore lus
    for (auto i = m_dossiers.constBegin(); i != m_dossiers.constEnd(); ++i)
        if (i.value()->isExpanded())
            r << i.key();
    r.sort();
    return r;
}

// Chaque dossier est déplié dès que son parent a été lu.
void Arborescence::deplier(const QStringList &dossiers)
{
    m_aDeplier = QSet<QString>(dossiers.begin(), dossiers.end());
    for (Element *e : m_dossiers.values())
        if (m_aDeplier.remove(cle(e->racine, e->entree.chemin)))
            e->setExpanded(true);
}

void Arborescence::menuElement(QTreeWidget *arbre, const QPoint &p)
{
    auto *i = arbre->itemAt(p);
    if (!i || !(i->flags() & Qt::ItemIsEnabled))
        return;
    const auto *e = arbre == m_arbre ? static_cast<Element *>(i) : nullptr;
    const QString chemin = i->data(0, RoleChemin).toString();
    if (chemin.isEmpty() || i->data(0, RoleSuite).isValid())
        return;
    const std::optional<Passage> trouve = passage(i) ? std::optional(*passage(i)) : std::nullopt;
    const QString recherche = m_filtre->text().trimmed();
    const bool dossier = e && e->entree.genre == Entree::Dossier, racine = e && !e->parent(), absent = e && e->absent;
    auto *m = new QMenu(this);
    m->setAttribute(Qt::WA_DeleteOnClose);
    if (absent)
        m->addAction(tr("Relocaliser ce dossier…"), this, [this, chemin] { emit relocaliser(chemin); });
    if (!dossier)
        m->addAction(tr("Ouvrir"), this, [=, this] { trouve ? emit passageChoisi(chemin, recherche, *trouve, false) : emit fichierChoisi(chemin); });
    if (const auto genre = Entree::genreDe(QFileInfo(chemin).suffix()); !dossier && (genre == Entree::Pdf || genre == Entree::Markdown))
        m->addAction(tr("Ouvrir à côté"), this, [=, this] { trouve ? emit passageChoisi(chemin, recherche, *trouve, true) : emit ouvrirACote(chemin); })->setEnabled(m_aCote && m_aCote(chemin));
    if (!e)
        m->addAction(tr("Montrer dans l'arborescence"), this, [this, chemin] {
            m_choisi = chemin;
            effacerFiltre();
        });
    if (!absent)
        m->addAction(dossier ? tr("Ouvrir dans le gestionnaire de fichiers") : tr("Ouvrir le dossier qui le contient"), this,
                     [this, d = dossier ? chemin : QFileInfo(chemin).path()] { emit montrer(d); });
    m->addAction(tr("Copier le chemin"), this, [chemin] { QGuiApplication::clipboard()->setText(chemin); });
    if (racine) {
        m->addSeparator();
        m->addAction(tr("Retirer ce dossier du coffre"), this, [this, chemin] { emit retirer(chemin); });
    }
    m->popup(arbre->viewport()->mapToGlobal(p));
}

// --- Filtre ---

void Arborescence::saisirFiltre(Recherche ou)
{
    chercherDans(ou);
    m_filtre->setFocus();
    m_filtre->selectAll();
}

bool Arborescence::effacerFiltre()
{
    if (m_filtre->text().isEmpty())
        return false;
    m_filtre->clear();
    return true;
}

void Arborescence::filtrer()
{
    m_frappe.stop();
    const QString t = m_filtre->text().trimmed();
    ++m_numero;
    m_resultats.clear();
    m_fini = false;
    if (t.isEmpty()) {
        m_explorateur->chercher(m_numero, {}, {}, false, false);
        if (m_ou == DansLesTextes)
            m_textes->chercher(m_numero, {}, false);
        m_relire = m_relireTextes = true; // la prochaine recherche relira les dossiers
        if (!m_coffre.id.isEmpty())
            m_pile->setCurrentIndex(Arbre);
        // Montre dans l'arborescence le fichier trouvé : celui ouvert, sinon celui sélectionné.
        if (m_choisi.isEmpty() && m_trouves->currentItem())
            m_choisi = m_trouves->currentItem()->data(0, RoleChemin).toString();
        m_trouves->clear();
        if (const QString f = std::exchange(m_choisi, {}); !f.isEmpty())
            reveler(f);
        return;
    }
    if (m_ou == DansLesTextes) {
        m_textes->chercher(m_numero, t, std::exchange(m_relireTextes, false));
        if (m_pile->currentIndex() != Trouves) { // sinon, les résultats précédents restent en attendant
            m_trouves->clear();
            m_bilan->setText(tr("Recherche…"));
            m_pile->setCurrentIndex(Trouves);
        }
        return;
    }
    m_explorateur->chercher(m_numero, t, m_coffre.dossiers, m_coffre.toutAfficher, m_relire);
    m_relire = false;
}

// Change ce que cherche le champ ; la première fois, les textes commencent à être lus.
void Arborescence::chercherDans(Recherche ou)
{
    m_bNoms->setChecked(ou == Noms);
    m_bTextes->setChecked(ou == DansLesTextes);
    m_filtre->setPlaceholderText(ou == Noms ? tr("Filtrer les fichiers") : tr("Chercher dans les textes"));
    m_frappe.setInterval(ou == Noms ? 150 : 300);
    if (std::exchange(m_ou, ou) == ou)
        return;
    m_lecture->hide(); // jusqu'à la prochaine nouvelle
    m_trouves->clear();
    m_bilan->setText(tr("Recherche…"));
    m_relireTextes = true;
    if (!m_filtre->text().trimmed().isEmpty())
        filtrer();
    else if (ou == DansLesTextes)
        m_textes->chercher(++m_numero, {}, std::exchange(m_relireTextes, false));
}

// Pendant la lecture, les réponses se suivent : ce qui est déjà montré garde sa
// place, et les fichiers nouveaux viennent après.
void Arborescence::recevoirTextes(int numero, const ResultatsTextes &r)
{
    if (numero != m_numero || m_ou != DansLesTextes || m_filtre->text().trimmed().isEmpty())
        return;
    if (r.echec) {
        m_bilan->setText(tr("Le texte des fichiers ne peut pas être gardé dans %1.").arg(Reglages::dossier()));
        return;
    }
    if (std::exchange(m_repondu, numero) != numero) {
        m_passages = r;
        m_trouves->clear();
        return montrerPassages();
    }
    QHash<QString, const FichierTrouve *> nouveaux;
    for (const FichierTrouve &f : r.trouves)
        nouveaux.insert(f.fichier.chemin, &f);
    ResultatsTextes suite = r;
    suite.trouves.clear();
    for (const FichierTrouve &f : std::as_const(m_passages.trouves))
        if (const auto *n = nouveaux.take(f.fichier.chemin))
            suite.trouves << (n->total == f.total ? f : *n);
        else if (r.fichiers > r.trouves.size()) // toujours trouvé, mais plus parmi les premiers
            suite.trouves << f;
    for (const FichierTrouve &f : r.trouves)
        if (nouveaux.contains(f.fichier.chemin))
            suite.trouves << f;
    m_passages = suite;
    montrerPassages();
}

const Passage *Arborescence::passage(const QTreeWidgetItem *i) const
{
    const QVariant f = i->data(0, RoleRang), p = i->data(0, RolePassage);
    if (!f.isValid() || f.toInt() >= m_passages.trouves.size() || p.toInt() >= m_passages.trouves[f.toInt()].passages.size())
        return nullptr;
    return &m_passages.trouves[f.toInt()].passages[p.toInt()];
}

void Arborescence::montrerPassages()
{
    // Rien ne doit bouger sous les yeux : même ligne choisie, même hauteur.
    const auto cle = [](const QTreeWidgetItem *i) { return i ? i->data(0, RoleChemin).toString() + u'\n' + i->data(0, RolePassage).toString() + u'\n' + i->text(0) : QString(); };
    const QString courant = cle(m_trouves->currentItem());
    const int hauteur = m_trouves->verticalScrollBar()->value();
    const auto *dernier = m_trouves->topLevelItem(m_trouves->topLevelItemCount() - 1);
    const bool deplie = dernier && dernier->data(0, RoleChemin).toString().isEmpty() && dernier->isExpanded();
    m_trouves->clear();

    QList<QTreeWidgetItem *> l;
    const auto ajouter = [](QTreeWidgetItem *parent, const Entree &e, const QString &detail) {
        auto *i = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem;
        etiqueter(i, e);
        i->setData(0, ListeArbre::RoleDetail, detail);
        return i;
    };
    for (int n = 0; n < m_passages.trouves.size(); ++n) {
        const FichierTrouve &f = m_passages.trouves[n];
        const bool pdf = f.fichier.genre == Entree::Pdf;
        const QString combien = pdf ? (f.total == 1 ? tr("1 page") : tr("%1 pages").arg(f.total)) : f.total == 1 ? tr("1 partie") : tr("%1 parties").arg(f.total);
        auto *i = ajouter(nullptr, f.fichier, combien + QStringLiteral(" · ") + cheminCourt(QFileInfo(f.fichier.chemin).path()));
        i->setData(0, RoleRang, n);
        i->setData(0, RolePassage, 0);
        for (int k = 0; k < f.passages.size(); ++k) {
            const Passage &p = f.passages[k];
            auto *x = new QTreeWidgetItem(i, {pdf ? tr("p. %1").arg(p.titre) : p.titre.isEmpty() ? tr("Début") : p.titre});
            x->setData(0, RoleChemin, f.fichier.chemin);
            x->setData(0, RoleRang, n);
            x->setData(0, RolePassage, k);
            x->setData(0, ListeArbre::RoleExtrait, p.extrait);
            x->setData(0, ListeArbre::RoleMots, QVariant::fromValue(p.mots));
        }
        if (const int reste = f.total - int(f.passages.size()); reste > 0) {
            auto *x = new QTreeWidgetItem(i, {pdf ? (reste == 1 ? tr("Montrer l'autre page") : tr("Montrer d'autres pages (%1)").arg(reste))
                                                  : (reste == 1 ? tr("Montrer l'autre partie") : tr("Montrer d'autres parties (%1)").arg(reste))});
            x->setData(0, RoleChemin, f.fichier.chemin);
            x->setData(0, RoleSuite, int(f.passages.size()));
            x->setData(0, ListeArbre::RolePetite, true);
        }
        l << i;
    }
    if (const auto &e = m_passages.ecartes; !e.isEmpty()) {
        auto *groupe = new QTreeWidgetItem({tr("Fichiers sans texte à fouiller"), QString::number(e.size())});
        groupe->setToolTip(0, tr("Leur texte n'a pas pu être lu : la recherche les ignore."));
        for (const auto &[f, etat] : e)
            ajouter(groupe, f, etat == BaseTextes::SansTexte ? tr("numérisé : des images, sans texte") : etat == BaseTextes::Protege ? tr("protégé par un mot de passe") : tr("illisible"));
        l << groupe;
    }
    m_trouves->addTopLevelItems(l);
    for (int n = 0; n < m_passages.trouves.size(); ++n)
        l[n]->setExpanded(true);
    if (deplie && !m_passages.ecartes.isEmpty())
        l.last()->setExpanded(true);
    if (!courant.isEmpty())
        for (QTreeWidgetItemIterator i(m_trouves); *i; ++i)
            if (cle(*i) == courant) {
                m_trouves->setCurrentItem(*i);
                break;
            }
    m_trouves->verticalScrollBar()->setValue(hauteur);

    const int n = m_passages.fichiers;
    QString s = n == 0 ? tr("Aucun résultat") : m_passages.passages == 1 ? tr("1 passage") : tr("%1 passages dans %2").arg(m_passages.passages).arg(n == 1 ? tr("1 fichier") : tr("%1 fichiers").arg(n));
    if (n > Textes::FICHIERS)
        s += tr(", les %1 premiers sont affichés").arg(Textes::FICHIERS);
    m_bilan->setText(s);
    m_pile->setCurrentIndex(Trouves);
}

void Arborescence::montrerTrouves()
{
    const QString courant = m_trouves->currentItem() ? m_trouves->currentItem()->data(0, RoleChemin).toString() : QString();
    // Seuls les premiers sont affichés : inutile de trier tout le reste.
    std::partial_sort(m_resultats.begin(), m_resultats.begin() + std::min<qsizetype>(MAX_TROUVES, m_resultats.size()), m_resultats.end(), [this](const Entree &a, const Entree &b) { return avant(a, b); });
    m_trouves->clear();
    QList<QTreeWidgetItem *> l;
    for (int k = 0; k < std::min<int>(MAX_TROUVES, int(m_resultats.size())); ++k) {
        const Entree &e = m_resultats[k];
        auto *i = new QTreeWidgetItem;
        etiqueter(i, e);
        i->setData(0, ListeArbre::RoleDetail, cheminCourt(QFileInfo(e.chemin).path()));
        l << i;
    }
    m_trouves->addTopLevelItems(l);
    if (!courant.isEmpty())
        for (auto *i : std::as_const(l))
            if (i->data(0, RoleChemin).toString() == courant)
                m_trouves->setCurrentItem(i);
    const int n = int(m_resultats.size());
    QString s = n == 0 ? (m_fini ? tr("Aucun fichier") : tr("Recherche…")) : n == 1 ? tr("1 fichier") : tr("%1 fichiers").arg(n);
    if (n > MAX_TROUVES)
        s += tr(", les %1 premiers sont affichés").arg(MAX_TROUVES);
    if (n && !m_fini)
        s += QStringLiteral("…");
    m_bilan->setText(s);
    m_pile->setCurrentIndex(Trouves);
}

// --- Mise à jour en direct ---

bool Arborescence::suivi(const Element *e)
{
    if (e->absent)
        return false;
    for (const QTreeWidgetItem *i = e; i; i = i->parent())
        if (!i->isExpanded())
            return false;
    return true;
}

// Seulement les dossiers dépliés, ce qui peut y faire apparaître ou disparaître
// un sous-dossier, et l'endroit où se trouve chaque dossier du coffre.
void Arborescence::surveiller()
{
    QVector<Repere> principaux, autres;
    for (Element *e : std::as_const(m_dossiers)) {
        if (!e->parent() && e->ancetre.inode)
            principaux << e->ancetre;
        if (!suivi(e)) { // sera relu en entier quand on le dépliera
            e->repere = {};
            e->sondes.clear();
            if (e->parent())
                e->disparus.clear();
            continue;
        }
        if (e->repere.inode)
            principaux << e->repere;
        for (const Sonde &s : std::as_const(e->sondes))
            autres += s.reperes;
    }
    if (!m_veille) {
        if (principaux.isEmpty() && autres.isEmpty())
            return;
        m_veille = true;
        connect(&Veilleur::instance(), &Veilleur::change, this, &Arborescence::changer);
    }
    Veilleur::instance().suivre(this, principaux, autres);
}

void Arborescence::changer(const QStringList &dossiers)
{
    for (Element *e : std::as_const(m_dossiers)) {
        const QString &ici = e->entree.chemin;
        if (!e->parent() && dossiers.contains(e->ancetre.chemin))
            m_explorateur->situer(ici);
        if (!suivi(e))
            continue;
        bool touche = false;
        for (const QString &d : dossiers) {
            if (d == ici) {
                touche = true;
            } else if (d.startsWith(ici + QLatin1Char('/'))) {
                const QString enfant = d.left(d.indexOf(QLatin1Char('/'), ici.size() + 1));
                if (e->sondes.contains(enfant)) {
                    e->changes.insert(enfant);
                    touche = true;
                }
            }
        }
        if (touche)
            demander(e, true);
    }
}

// Un dossier du coffre a pu disparaître, revenir ou être remplacé par un autre.
void Arborescence::situer(const QString &racine, const Repere &ici, const Repere &ancetre)
{
    Element *e = m_dossiers.value(cle(racine, racine));
    if (!e)
        return;
    const bool remplace = ici.inode && e->situation.inode && !ici.memeDossier(e->situation);
    e->situation = ici;
    e->ancetre = ancetre;
    m_surveillance.start();
    if (e->absent == (ici.inode != 0) || remplace)
        demander(e, true);
}

// Un fichier recompilé ou enregistré peut disparaître un instant : vrai tant
// qu'il est trop tôt pour le retirer.
bool Arborescence::patienter(Element *e, const QString &chemin)
{
    auto i = e->disparus.find(chemin);
    if (i == e->disparus.end())
        i = e->disparus.insert(chemin, QDeadlineTimer(DELAI));
    return !i->hasExpired();
}

void Arborescence::rappeler(Element *e)
{
    if (std::exchange(e->rappel, true))
        return;
    QTimer::singleShot(DELAI + 50, this, [this, k = cle(e->racine, e->entree.chemin)] {
        Element *x = m_dossiers.value(k);
        if (!x)
            return;
        x->rappel = false;
        if (suivi(x) || !x->parent())
            demander(x, true);
    });
}
