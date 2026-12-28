#include "OngletMarkdown.h"
#include "Bande.h"
#include "BarreRecherche.h"
#include "Icones.h"
#include "ListeArbre.h"
#include "markdown/LiensMd.h"
#include "pdf/Guetteur.h"
#include "reglages/Lecture.h"
#include <QCoreApplication>
#include <QClipboard>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QMenu>
#include <QPointer>
#include <QScrollBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QThreadPool>
#include <QToolButton>
#include <QTreeWidget>
#include <algorithm>
#include <utility>

namespace {
constexpr qint64 MAX_FICHIER = 8 << 20; // au-delà, ce n'est plus un texte à lire
constexpr int MAX_IMAGE = 2000;         // pixels de large, gardés en mémoire
enum { RoleFeuille = Qt::UserRole };

// Travaille hors du fil de l'interface, puis rend le résultat si l'onglet existe encore.
template <class Travail, class Suite> void enFond(OngletMarkdown *o, Travail travail, Suite suite)
{
    QThreadPool::globalInstance()->start([garde = QPointer<OngletMarkdown>(o), travail, suite] {
        const auto r = travail();
        if (auto *app = QCoreApplication::instance())
            QMetaObject::invokeMethod(app, [garde, suite, r] {
                if (garde)
                    suite(r);
            }, Qt::QueuedConnection);
    });
}

QImage lireImage(const QString &chemin)
{
    QImageReader l(chemin);
    l.setAutoTransform(true);
    if (const QSize t = l.size(); t.width() > MAX_IMAGE)
        l.setScaledSize(t.scaled(MAX_IMAGE, t.height(), Qt::KeepAspectRatio));
    return l.read();
}

QString titre(const Markdown::Feuille &f)
{
    QString r;
    for (const Markdown::Morceau &m : f.noeud->texte)
        r += m.genre == Markdown::Morceau::Saut ? QStringLiteral(" ") : m.texte;
    return r;
}
} // namespace

OngletMarkdown::OngletMarkdown(const QString &chemin, const QStringList &coffre, QWidget *parent) : Onglet(chemin, parent), m_coffre(coffre)
{
    construire();
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);
    message(tr("Ouverture…"));
}

OngletMarkdown::~OngletMarkdown()
{
    *m_stop = true;
    enregistrerPosition();
    suivreFichier(false);
    m_vue->disconnect(this);
}

void OngletMarkdown::construire()
{
    const auto bouton = [this](const QString &ic, const QString &aide) { return boutonOutil(ic, aide, this); };

    // Mêmes lignes et mêmes mesures que pour un PDF (voir PanneauPdf).
    m_precedent = bouton("precedent", tr("Revenir en arrière dans ce fichier (Alt+Gauche)"));
    m_suivant = bouton("suivant", tr("Avancer de nouveau dans ce fichier (Alt+Droite)"));
    connect(m_precedent, &QToolButton::clicked, this, &OngletMarkdown::precedent);
    connect(m_suivant, &QToolButton::clicked, this, &OngletMarkdown::suivant);
    majHistorique();
    m_fil = new QLabel(this);
    m_fil->setObjectName(QStringLiteral("fil"));
    m_fil->setTextFormat(Qt::RichText);
    m_fil->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    majFil();
    auto *l1 = new QHBoxLayout;
    l1->setContentsMargins(10, 6, 10, 6);
    l1->setSpacing(3);
    l1->addWidget(m_precedent);
    l1->addWidget(m_suivant);
    l1->addSpacing(7);
    l1->addWidget(m_fil, 1);

    m_bSommaire = bouton("sommaire", tr("Sommaire (F9)"));
    m_bSommaire->setCheckable(true);
    m_bSommaire->setEnabled(false);
    connect(m_bSommaire, &QToolButton::clicked, this, [this](bool oui) {
        m_sommaireVoulu = oui;
        m_sommaire->setVisible(oui);
        m_enregistrer.start();
    });
    auto *moins = bouton("moins", tr("Réduire (-)"));
    auto *plus = bouton("plus", tr("Agrandir (+)"));
    m_bZoom = new QToolButton(this);
    m_bZoom->setAutoRaise(true);
    m_bZoom->setFixedHeight(30);
    m_bZoom->setToolTip(tr("Taille du texte"));
    m_bZoom->setPopupMode(QToolButton::InstantPopup);
    m_bZoom->setFocusPolicy(Qt::NoFocus);
    auto *menu = new QMenu(m_bZoom);
    for (const int z : {80, 90, 100, 110, 125, 150, 175, 200})
        menu->addAction(tr("%1 %").arg(z), this, [this, z] { m_vue->definirZoom(z / 100.0); });
    m_bZoom->setMenu(menu);
    auto *crayon = bouton("modifier", tr("Modifier dans l'éditeur habituel"));
    connect(crayon, &QToolButton::clicked, this, &OngletMarkdown::modifier);
    auto *loupe = bouton("chercher", tr("Chercher dans ce fichier (Ctrl+F ou /)"));
    connect(loupe, &QToolButton::clicked, this, &OngletMarkdown::ouvrirRecherche);
    auto *l2 = new QHBoxLayout;
    l2->setContentsMargins(10, 6, 10, 5);
    l2->setSpacing(3);
    l2->addWidget(m_bSommaire);
    l2->addSpacing(15);
    l2->addWidget(moins);
    l2->addWidget(plus);
    l2->addWidget(m_bZoom);
    l2->addStretch(1);
    l2->addWidget(crayon);
    l2->addWidget(loupe);

    m_recherche = new BarreRecherche(tr("Chercher dans ce fichier"), this);
    m_sommaire = new ListeArbre(ListeArbre::Sommaire, this);
    m_sommaire->hide();
    m_vue = new MdVue(this);
    m_message = new QLabel(this);
    m_message->setAlignment(Qt::AlignCenter);
    m_message->setWordWrap(true);
    m_pile = new QStackedWidget(this);
    m_pile->addWidget(m_message);
    m_pile->addWidget(m_vue);
    m_partage = new QSplitter(this);
    m_partage->addWidget(m_sommaire);
    m_partage->addWidget(m_pile);
    m_partage->setCollapsible(1, false);
    m_partage->setStretchFactor(1, 1);
    m_partage->setSizes({289, 900});

    m_outils = new QWidget(this);
    auto *lo = new QVBoxLayout(m_outils);
    lo->setContentsMargins(0, 0, 0, 0);
    lo->setSpacing(0);
    lo->addLayout(l1);
    lo->addLayout(l2);
    m_filet = Bande::filet(this);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    l->addWidget(m_outils);
    l->addWidget(m_recherche);
    l->addWidget(m_filet);
    l->addWidget(m_partage, 1);

    connect(moins, &QToolButton::clicked, this, [this] { m_vue->zoomer(false); });
    connect(plus, &QToolButton::clicked, this, [this] { m_vue->zoomer(true); });
    connect(m_vue, &MdVue::zoomChange, this, [this] {
        majZoom();
        m_enregistrer.start();
    });
    majZoom();
    connect(m_vue, &MdVue::lienActive, this, &OngletMarkdown::suivreLien);
    connect(m_vue, &MdVue::menuDemande, this, &OngletMarkdown::demanderMenu);
    connect(m_vue, &MdVue::deplace, this, [this] {
        enLecture() ? consulter() : m_enregistrer.start(); // voir OngletPdf
        if (!m_suivreSommaire.isActive())
            m_suivreSommaire.start();
    });
    connect(m_vue, &MdVue::rechercheChangee, this, [this] { m_recherche->compter(m_vue->resultatCourant(), m_vue->nbResultats(), true); });
    connect(m_recherche, &BarreRecherche::chercher, m_vue, &MdVue::chercher);
    connect(m_recherche, &BarreRecherche::aller, m_vue, &MdVue::resultatSuivant);
    connect(m_recherche, &BarreRecherche::fermee, this, [this] { m_vue->setFocus(); });
    connect(m_sommaire, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *i) {
        retenir();
        const int f = i->data(0, RoleFeuille).toInt();
        m_vue->montrer(f);
        m_choisi = f;
        m_hauteurChoisie = m_vue->verticalScrollBar()->value();
        m_vue->setFocus();
    });

    m_enregistrer.setSingleShot(true);
    m_enregistrer.setInterval(2000);
    connect(&m_enregistrer, &QTimer::timeout, this, &OngletMarkdown::enregistrerPosition);
    m_suivreSommaire.setSingleShot(true);
    m_suivreSommaire.setInterval(50);
    connect(&m_suivreSommaire, &QTimer::timeout, this, &OngletMarkdown::suivreSommaire);
    // Un éditeur peut effacer le fichier un instant avant de le réécrire : n'en
    // parler que si cela dure.
    m_delai.setSingleShot(true);
    m_delai.setInterval(3000);
    connect(&m_delai, &QTimer::timeout, this, [this] {
        m_avertir = true;
        majFil();
    });
    m_attente.setSingleShot(true);
    m_attente.setInterval(1000);
    connect(&m_attente, &QTimer::timeout, this, [this] { lire(false, true); });
    connect(&Guetteur::instance(), &Guetteur::change, this, [this](const QString &fichier) {
        if (fichier == m_suivi)
            lire(false);
    });
}

// --- Lecture du fichier ---

void OngletMarkdown::suivreFichier(bool oui)
{
    if (!m_suivi.isEmpty())
        Guetteur::instance().oublier(m_suivi);
    m_suivi = oui ? m_chemin : QString();
    if (oui)
        Guetteur::instance().suivre(m_suivi);
}

void OngletMarkdown::charger()
{
    if (std::exchange(m_demande, true))
        return;
    suivreFichier(true);
    lire(false);
}

void OngletMarkdown::recharger()
{
    if (!m_demande)
        return;
    m_avertir = true; // la réponse est attendue
    lire(true, true);
}

void OngletMarkdown::definirChemin(const QString &chemin)
{
    m_chemin = chemin;
    if (m_demande) {
        suivreFichier(true);
        lire(false);
    }
    majFil();
    enregistrerPosition();
}

void OngletMarkdown::lire(bool forcer, bool vide)
{
    const QString actuelle = m_document && !forcer ? m_document->source : QString();
    enFond(this, [chemin = m_chemin, actuelle, connu = m_document && !forcer] {
        Version r;
        QFile f(chemin);
        if (!QFileInfo(chemin).isFile()) {
            r.etat = Absent;
        } else if (f.size() > MAX_FICHIER) {
            r.etat = TropGrand;
        } else if (!f.open(QIODevice::ReadOnly)) {
            r.etat = Illisible;
        } else {
            const QByteArray octets = f.readAll();
            if (f.error() != QFile::NoError)
                r.etat = Illisible;
            else if (const QString s = Markdown::decoder(octets); !connu || s != actuelle)
                r.document = Markdown::lire(s);
        }
        return r;
    }, [this, vide, numero = ++m_lecture](const Version &v) {
        if (numero == m_lecture)
            recevoir(v, vide);
    });
}

void OngletMarkdown::recevoir(const Version &v, bool vide)
{
    m_etat = v.etat;
    if (v.etat != Lu) {
        if (!m_charge)
            return message(v.etat == Absent      ? tr("Ce fichier est introuvable.")
                           : v.etat == TropGrand ? tr("Ce fichier est trop grand pour être affiché.")
                                                 : tr("Ce fichier ne peut pas être lu."));
        if (!m_avertir && !m_delai.isActive())
            m_delai.start();
        return majFil();
    }
    if (v.document && v.document->source.isEmpty() && m_charge && !m_document->source.isEmpty() && !vide)
        return m_attente.start(); // peut-être en cours d'écriture
    m_attente.stop();
    m_delai.stop();
    m_avertir = false;
    majFil();
    if (!v.document)
        return;

    if (std::exchange(m_charge, true)) {
        const QVector<int> suite = m_vue->definirDocument(v.document);
        m_document = v.document;
        for (auto *h : {&m_avant, &m_apres})
            for (MdVue::Position &p : *h)
                p.feuille = suite.value(p.feuille);
        m_choisi = -1;
        remplirSommaire();
        chercherImages();
        emit recharge();
        return;
    }
    m_document = v.document;
    const bool connue = m_reprise || Lecture::lireMd(m_chemin, m_reprise.emplace());
    const PositionMd p = *std::exchange(m_reprise, {});
    m_sommaireVoulu = p.sommaire;
    if (p.zoom > 0)
        m_vue->definirZoom(p.zoom);
    m_pile->setCurrentWidget(m_vue);
    m_vue->definirDocument(v.document, p.appels);
    remplirSommaire();
    if (connue && !m_ancre) {
        // Le fichier a pu changer depuis : le même texte, au plus près de sa place.
        const auto &f = v.document->feuilles;
        int ici = std::clamp(p.texte, 0, std::max(0, int(f.size()) - 1));
        for (int ecart = 0; ecart < f.size() && !p.debut.isEmpty(); ++ecart) {
            const auto est = [&](int i) { return i >= 0 && i < f.size() && f[i].texte.startsWith(p.debut); };
            if (est(ici - ecart) || est(ici + ecart)) {
                ici = est(ici - ecart) ? ici - ecart : ici + ecart;
                break;
            }
        }
        m_vue->allerA({ici, p.decalage});
    }
    if (m_ancre)
        allerAncre(*std::exchange(m_ancre, {}));
    m_avant.clear();
    majHistorique();
    if (enLecture()) {
        m_vue->setFocus();
        consulter();
    }
    chercherImages();
    emit charge();
}

void OngletMarkdown::chercherImages()
{
    const QStringList noms = m_document->images();
    const int numero = ++m_images;
    if (noms.isEmpty())
        return m_vue->definirImages({});
    enFond(this, [noms, chemin = m_chemin, coffre = m_coffre, stop = m_stop] {
        QVector<Markdown::Cible> cibles;
        for (const QString &n : noms)
            cibles << Markdown::analyser(n, false);
        const auto trouves = Markdown::trouver(cibles, chemin, coffre, *stop);
        QHash<QString, QImage> r;
        for (qsizetype i = 0; i < noms.size() && !*stop; ++i)
            if (!trouves[i].fichiers.isEmpty())
                if (const QImage im = lireImage(trouves[i].fichiers.first()); !im.isNull())
                    r.insert(noms[i], im);
        return r;
    }, [this, numero](const QHash<QString, QImage> &r) {
        if (numero == m_images)
            m_vue->definirImages(r);
    });
}

void OngletMarkdown::consulter()
{
    noterLecture();
    m_enregistrer.start();
}

void OngletMarkdown::enregistrerPosition()
{
    if (!m_charge)
        return;
    m_enregistrer.stop();
    if (lu()) { // sinon il a seulement été affiché, de l'autre côté
        PositionMd p = lecture();
        p.vu = QDateTime::fromMSecsSinceEpoch(lu());
        Lecture::ecrireMd(m_chemin, p);
    }
    if (copie())
        emit etatChange();
}

PositionMd OngletMarkdown::lecture() const
{
    if (!m_charge) {
        PositionMd p;
        if (m_reprise)
            p = *m_reprise;
        else
            Lecture::lireMd(m_chemin, p);
        return p;
    }
    MdVue::Position p = m_vue->position();
    const auto &f = m_document->feuilles;
    QString debut;
    if (!(p == MdVue::Position{})) {
        // Repérée par un texte unique, pour la retrouver même si le fichier est
        // régénéré entre-temps ; « ↑ haut » ou un trait n'y aideraient pas.
        QHash<QString, int> fois;
        for (const Markdown::Feuille &x : f)
            ++fois[x.texte.left(80)];
        for (int i = p.feuille; i < std::min(p.feuille + 12, int(f.size())) && debut.isEmpty(); ++i)
            if (const QString t = f[i].texte.left(80); !t.trimmed().isEmpty() && fois[t] == 1 && m_vue->estAffichee(i)) {
                debut = t;
                p = m_vue->positionDepuis(i);
            }
    }
    return {p.feuille, p.decalage, debut, m_vue->zoom(), m_sommaireVoulu, m_vue->appels(), {}};
}

// --- Le même fichier dans plusieurs onglets ---

void OngletMarkdown::imiter(const Onglet &autre)
{
    const auto &x = static_cast<const OngletMarkdown &>(autre);
    m_reprise = x.lecture();
    m_endroit = x.m_endroit;
}

QJsonObject OngletMarkdown::etatCopie() const { return {{"position", Lecture::versJson(lecture())}, {"endroit", m_endroit}, {"lu", double(lu())}}; }

void OngletMarkdown::restaurerCopie(const QJsonObject &o)
{
    m_reprise = Lecture::mdDepuisJson(o[u"position"].toObject());
    m_endroit = o[u"endroit"].toString();
    reprendreLecture(qint64(o[u"lu"].toDouble()));
}

// --- Liens et déplacements ---

void OngletMarkdown::suivreLien(const QString &lien, bool wiki)
{
    const Markdown::Cible c = Markdown::analyser(lien, wiki);
    const int numero = ++m_recherches;
    switch (c.genre) {
    case Markdown::Cible::Web: emit adresseVisee(c.texte); break;
    case Markdown::Cible::Ici: allerAncre(c.texte); break;
    case Markdown::Cible::Refuse: emit probleme(tr("Ce lien ne peut pas être ouvert :\n%1").arg(lien)); break;
    case Markdown::Cible::Fichier:
        enFond(this, [c, chemin = m_chemin, coffre = m_coffre, stop = m_stop] { return Markdown::trouver({c}, chemin, coffre, *stop).first(); },
               [this, lien, numero](const Markdown::Trouvaille &t) {
                   if (numero != m_recherches)
                       return; // un autre lien a été suivi depuis
                   if (t.fichiers.isEmpty())
                       emit probleme(m_coffre.isEmpty() ? tr("Le fichier visé par ce lien est introuvable :\n%1").arg(lien)
                                                        : tr("Le fichier visé par ce lien est introuvable, même ailleurs dans le coffre :\n%1").arg(lien));
                   else
                       emit fichiersVises(t.fichiers, t.ancre);
               });
        break;
    }
}

void OngletMarkdown::demanderMenu(const QPoint &ecran, const QString &lien, bool wiki)
{
    if (lien.isEmpty())
        return emit menuDemande(ecran, {}, {});
    std::function<void()> copier;
    if (Markdown::analyser(lien, wiki).genre != Markdown::Cible::Ici)
        copier = [this, lien, wiki] { copierLien(lien, wiki); };
    emit menuDemande(ecran, [this, lien, wiki] { suivreLien(lien, wiki); }, copier);
}

void OngletMarkdown::copierLien(const QString &lien, bool wiki)
{
    const Markdown::Cible c = Markdown::analyser(lien, wiki);
    if (c.genre != Markdown::Cible::Fichier)
        return QGuiApplication::clipboard()->setText(c.texte.isEmpty() ? lien : c.texte);
    enFond(this, [c, chemin = m_chemin, coffre = m_coffre, stop = m_stop] { return Markdown::trouver({c}, chemin, coffre, *stop).first(); },
           [lien](const Markdown::Trouvaille &t) { // introuvable : tel qu'écrit ; homonymes : un par ligne
               QGuiApplication::clipboard()->setText(t.fichiers.isEmpty() ? lien : t.fichiers.join(u'\n'));
           });
}

void OngletMarkdown::allerAncre(const QString &ancre)
{
    if (!m_charge) {
        m_ancre = ancre;
        return;
    }
    if (ancre.trimmed().isEmpty())
        return;
    const qsizetype bloc = ancre.lastIndexOf(u'^');
    int f = bloc >= 0 && (bloc == 0 || ancre[bloc - 1] == u'#') ? m_document->bloc(ancre.mid(bloc + 1).trimmed()) : -1;
    if (f < 0)
        f = m_document->titre(ancre);
    if (f < 0)
        return emit probleme(tr("Cet endroit n'existe pas dans « %1 » :\n%2").arg(QFileInfo(m_chemin).completeBaseName(), ancre));
    retenir();
    m_vue->montrer(f);
}

void OngletMarkdown::retenir()
{
    m_avant.append(m_vue->position());
    if (m_avant.size() > 200)
        m_avant.removeFirst();
    m_apres.clear();
    majHistorique();
}

void OngletMarkdown::precedent()
{
    if (!m_charge || m_avant.isEmpty())
        return;
    m_apres.append(m_vue->position());
    m_vue->allerA(m_avant.takeLast());
    majHistorique();
}

void OngletMarkdown::suivant()
{
    if (!m_charge || m_apres.isEmpty())
        return;
    m_avant.append(m_vue->position());
    m_vue->allerA(m_apres.takeLast());
    majHistorique();
}

void OngletMarkdown::majHistorique()
{
    m_precedent->setEnabled(!m_avant.isEmpty());
    m_suivant->setEnabled(!m_apres.isEmpty());
}

// --- Sommaire ---

void OngletMarkdown::basculerSommaire()
{
    if (m_bSommaire->isEnabled())
        m_bSommaire->click();
}

bool OngletMarkdown::aSommaire() const { return m_bSommaire->isEnabled(); }
bool OngletMarkdown::sommaireMontre() const { return !m_sommaire->isHidden(); }

void OngletMarkdown::remplirSommaire()
{
    // Au rechargement : garder ce qui est déplié et l'endroit affiché.
    const auto cle = [](const QTreeWidgetItem *i) {
        QString s;
        for (; i; i = i->parent())
            s += i->text(0) + u'\n';
        return s;
    };
    QHash<QString, bool> deplies;
    for (QTreeWidgetItemIterator i(m_sommaire); *i; ++i)
        if ((*i)->childCount())
            deplies.insert(cle(*i), (*i)->isExpanded());
    const int hauteur = m_sommaire->verticalScrollBar()->value();
    m_sommaire->clear();
    QVector<std::pair<int, QTreeWidgetItem *>> parents; // niveau du titre
    const auto &f = m_document->feuilles;
    for (int n = 0; n < f.size(); ++n) {
        if (f[n].noeud->genre != Markdown::Noeud::Titre)
            continue;
        const int niveau = f[n].noeud->niveau;
        while (!parents.isEmpty() && parents.last().first >= niveau)
            parents.removeLast();
        const QString texte = titre(f[n]);
        auto *i = new QTreeWidgetItem(parents.isEmpty() ? m_sommaire->invisibleRootItem() : parents.last().second, {texte, QString()});
        i->setToolTip(0, texte.toHtmlEscaped());
        i->setData(0, RoleFeuille, n);
        parents.append({niveau, i});
    }
    for (QTreeWidgetItemIterator i(m_sommaire); *i; ++i)
        (*i)->setExpanded(deplies.value(cle(*i), !(*i)->parent())); // au départ : le premier niveau
    const bool present = m_sommaire->topLevelItemCount() > 0;
    m_bSommaire->setEnabled(present);
    m_bSommaire->setChecked(present && m_sommaireVoulu);
    m_bSommaire->setToolTip(present ? tr("Sommaire (F9)") : tr("Ce fichier n'a pas de titres"));
    m_sommaire->setVisible(present && m_sommaireVoulu);
    suivreSommaire();
    if (!deplies.isEmpty())
        m_sommaire->verticalScrollBar()->setValue(hauteur);
}

// Met en évidence le titre où l'on se trouve.
void OngletMarkdown::suivreSommaire()
{
    if (m_vue->verticalScrollBar()->value() != m_hauteurChoisie)
        m_choisi = -1;
    const int feuille = m_choisi >= 0 ? m_choisi : m_vue->titreCourant();
    QTreeWidgetItem *choix = nullptr;
    for (QTreeWidgetItemIterator i(m_sommaire); *i && !choix; ++i)
        if ((*i)->data(0, RoleFeuille).toInt() == feuille)
            choix = *i;
    // Sans déplier : si le titre est caché, on montre son parent visible.
    for (auto *p = choix ? choix->parent() : nullptr; p; p = p->parent())
        if (!p->isExpanded())
            choix = p;
    m_sommaire->setCurrentItem(choix);
    m_endroit = feuille >= 0 ? titre(m_document->feuilles[feuille]) : m_sommaire->topLevelItemCount() ? tr("début") : QString();
    emit endroitChange();
}

// --- Outils ---

void OngletMarkdown::ouvrirRecherche() { m_recherche->ouvrir(m_vue->nbResultats() == 0); }
bool OngletMarkdown::fermerRecherche() { return m_recherche->fermer(); }

void OngletMarkdown::resultat(bool avant)
{
    if (m_recherche->isHidden())
        ouvrirRecherche();
    else
        m_vue->resultatSuivant(avant);
}

void OngletMarkdown::masquerOutils(bool oui)
{
    m_outils->setHidden(oui);
    m_filet->setHidden(oui);
}

void OngletMarkdown::definirCote(bool actif, bool trait)
{
    m_coteActif = actif;
    layout()->setContentsMargins(0, trait ? HAUT_TRAIT : 0, 0, 0);
}

int OngletMarkdown::placeSommaire() const { return m_sommaire->isHidden() ? 0 : m_sommaire->width() + m_partage->handleWidth(); }

void OngletMarkdown::message(const QString &texte)
{
    m_message->setText(texte);
    m_pile->setCurrentWidget(m_message);
}

void OngletMarkdown::majFil()
{
    QString remarque;
    if (m_avertir && m_etat != Lu)
        remarque = m_etat == Absent      ? tr("fichier absent, dernière version affichée")
                   : m_etat == TropGrand ? tr("nouveau fichier trop grand, version précédente affichée")
                                         : tr("nouveau fichier illisible, version précédente affichée");
    m_fil->setText(texteFil(m_chemin, remarque));
    m_fil->setToolTip(m_chemin.toHtmlEscaped());
}

void OngletMarkdown::majZoom() { m_bZoom->setText(tr("%1 %").arg(qRound(m_vue->zoom() * 100))); }

void OngletMarkdown::changeEvent(QEvent *e)
{
    Onglet::changeEvent(e);
    if (e->type() == QEvent::PaletteChange)
        majFil(); // ses couleurs sont dans le texte
}
