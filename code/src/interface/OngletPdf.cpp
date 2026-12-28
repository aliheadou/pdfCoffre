#include "OngletPdf.h"
#include "Fiches.h"
#include "Icones.h"
#include "ListeArbre.h"
#include "Milieu.h"
#include "PanneauPdf.h"
#include "Proprietes.h"
#include "pdf/Liens.h"
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QJsonObject>
#include <QMenu>
#include <QScrollBar>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <utility>

namespace {
enum { RoleDest = Qt::UserRole, RoleFichier, RoleAdresse };

std::optional<PdfLien> lienDuTitre(const QTreeWidgetItem *i) // du sommaire
{
    if (!i)
        return {};
    PdfLien lien;
    lien.dest = i->data(0, RoleDest).value<PdfDest>();
    const QString fichier = i->data(0, RoleFichier).toString(), adresse = i->data(0, RoleAdresse).toString();
    if (!fichier.isEmpty()) {
        lien.genre = PdfLien::AutrePdf;
        lien.cible = fichier;
    } else if (!adresse.isEmpty()) {
        lien.genre = PdfLien::Adresse;
        lien.cible = adresse;
    } else if (lien.dest.page < 0) {
        return {};
    }
    return lien;
}
}

OngletPdf::OngletPdf(const QString &chemin, const std::optional<PdfDest> &dest, QWidget *parent) : Onglet(chemin, parent)
{
    m_aSommaire = new QAction(icone(QStringLiteral("sommaire")), tr("Sommaire (F9)"), this);
    m_aSommaire->setCheckable(true);
    m_aSommaire->setEnabled(false);
    m_sommaire = new ListeArbre(ListeArbre::Sommaire, this);
    m_sommaire->hide();
    m_partage = new QSplitter(this);
    new Milieu(m_partage, [this] { return largeurGauche(0.5); });
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_partage);

    connect(m_aSommaire, &QAction::toggled, this, &OngletPdf::montrerSommaire);
    connect(m_sommaire, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *i) {
        if (const auto lien = lienDuTitre(i)) {
            vue()->setFocus();
            emit lienActive(*lien);
        }
    });
    connect(m_sommaire, &ListeArbre::clicMolette, this, [this](QTreeWidgetItem *i) {
        if (const auto lien = lienDuTitre(i)) {
            vue()->setFocus();
            suivreEnFace(*lien);
        }
    });
    m_sommaire->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_sommaire, &QWidget::customContextMenuRequested, this, [this](const QPoint &p) {
        const auto lien = lienDuTitre(m_sommaire->itemAt(p));
        if (!lien)
            return;
        auto *m = new QMenu(this);
        m->setAttribute(Qt::WA_DeleteOnClose);
        actions(*lien).remplir(m, this);
        m->popup(m_sommaire->viewport()->mapToGlobal(p));
    });
    connect(m_partage, &QSplitter::splitterMoved, this, [this] {
        const auto t = m_partage->sizes();
        const int s = placeSommaire();
        if (doubleVue() && t[0] + t[1] > s)
            m_part = t[0] == largeurGauche(0.5) ? 0.5 : std::clamp(double(t[0] - s) / (t[0] + t[1] - s), 0.1, 0.9);
        m_enregistrer.start();
    });
    m_enregistrer.setSingleShot(true);
    m_enregistrer.setInterval(2000);
    connect(&m_enregistrer, &QTimer::timeout, this, &OngletPdf::enregistrerPosition);

    m_actif = ajouterPanneau();
    m_actif->accueillirSommaire(m_sommaire, m_largeurSommaire);
    PositionLecture p;
    if (Lecture::lire(chemin, p))
        m_actif->appliquer(p, !dest);
    if (dest)
        m_actif->allerADest(*dest);
    presenter();
}

OngletPdf::~OngletPdf()
{
    enregistrerPosition();
    for (PanneauPdf *p : std::as_const(m_panneaux))
        p->disconnect(this);
    qDeleteAll(m_panneaux);
}

PanneauPdf *OngletPdf::ajouterPanneau()
{
    auto *p = new PanneauPdf(m_chemin, m_aSommaire, this);
    m_panneaux << p;
    m_partage->addWidget(p);
    m_partage->setCollapsible(m_partage->indexOf(p), false);
    m_partage->setStretchFactor(m_partage->indexOf(p), 1);
    connect(p, &PanneauPdf::sommaireElargi, this, [this] {
        if (m_sommaire->width() > 0) // sinon replié jusqu'au bord
            m_largeurSommaire = m_sommaire->width();
    });
    connect(p, &PanneauPdf::choisi, this, [this, p] { activer(p); });
    connect(p, &PanneauPdf::dedoubler, this, &OngletPdf::basculerDouble);
    connect(p, &PanneauPdf::fermer, this, [this, p] { fermerMoitie(p); });
    connect(p, &PanneauPdf::lienActive, this, [this, p](const PdfLien &lien) {
        activer(p);
        emit lienActive(lien);
    });
    connect(p, &PanneauPdf::lienEnFace, this, [this, p](const PdfLien &lien) {
        activer(p);
        suivreEnFace(lien);
    });
    connect(p, &PanneauPdf::menuDemande, this, [this, p](const QPoint &ecran, const std::optional<PdfLien> &lien) {
        activer(p); // le menu agit sur la moitié où l'on clique
        demanderMenu(ecran, lien);
    });
    connect(p, &PanneauPdf::pageChangee, this, [this, p](int page) {
        if (p == m_actif) {
            suivreSommaire(page);
            noterAvancement();
        }
    });
    // De l'autre côté, il défile aussi quand sa largeur change ; la molette est vue par la fenêtre.
    connect(p, &PanneauPdf::defile, this, [this] { enLecture() ? consulter() : m_enregistrer.start(); });
    connect(p, &PanneauPdf::reglageChange, this, [this] { m_enregistrer.start(); });
    connect(p, &PanneauPdf::recharge, this, [this, p] {
        if (p == m_panneaux.first()) {
            remplirSommaire();
            Fiches::instance().relire(m_chemin);
        }
        noterAvancement();
    });
    connect(p, &PanneauPdf::charge, this, [this, p] {
        if (p == m_panneaux.first())
            remplirSommaire();
        if (p == m_actif && enLecture())
            p->vue()->setFocus();
        chargerAutre(p);
        if (!std::exchange(m_ouvert, true)) {
            if (enLecture())
                consulter();
            noterAvancement();
            emit charge();
        }
    });
    connect(p, &PanneauPdf::echec, this, [this, p] { chargerAutre(p); });
    return p;
}

void OngletPdf::demanderMenu(const QPoint &ecran, const std::optional<PdfLien> &lien)
{
    emit menuDemande(ecran, lien ? actions(*lien) : ActionsLien());
}

ActionsLien OngletPdf::actions(const PdfLien &lien)
{
    ActionsLien a;
    a.suivre = [this, lien] { emit lienActive(lien); };
    if (lien.genre == PdfLien::Interne && lien.dest.page >= 0) {
        a.enFace = [this, lien] { montrerEnFace(lien.dest); };
        a.dansOnglet = [this, lien] { emit lienDansOnglet(lien.dest); };
    } else if (lien.genre != PdfLien::Interne && lien.genre != PdfLien::Action) {
        a.copier = [cible = lien.cible, chemin = m_chemin] {
            const CibleLien c = analyserLien(cible, chemin);
            QGuiApplication::clipboard()->setText(c.chemin.isEmpty() ? cible : c.chemin);
        };
    }
    return a;
}

void OngletPdf::suivreEnFace(const PdfLien &lien)
{
    const auto a = actions(lien);
    (a.enFace ? a.enFace : a.suivre)();
}

// La seconde vue est lue après la première, avec le même mot de passe : il
// n'est demandé qu'une fois.
void OngletPdf::chargerAutre(PanneauPdf *lu)
{
    for (PanneauPdf *p : std::as_const(m_panneaux))
        if (p != lu)
            p->charger(lu->motDePasse());
}

void OngletPdf::charger()
{
    if (!std::exchange(m_demande, true))
        m_panneaux.first()->charger(m_motDePasse);
}

void OngletPdf::recharger()
{
    for (PanneauPdf *p : std::as_const(m_panneaux))
        p->recharger();
}

void OngletPdf::consulter()
{
    noterLecture();
    noterAvancement();
    m_enregistrer.start();
}

void OngletPdf::definirChemin(const QString &chemin)
{
    m_chemin = chemin;
    for (PanneauPdf *p : std::as_const(m_panneaux))
        p->definirChemin(chemin);
    enregistrerPosition();
}

// --- Document scindé ---

PdfVue *OngletPdf::moitie(int i) const { return m_panneaux[i]->vue(); }
int OngletPdf::moitieActive() const { return int(m_panneaux.indexOf(m_actif)); }

void OngletPdf::activer(PanneauPdf *p)
{
    if (p == m_actif)
        return;
    m_actif = p;
    presenter();
    suivreSommaire(p->vue()->pageCourante());
    noterAvancement();
    // Le clavier suit, même après un clic sur un bouton, qui ne le prend pas.
    const auto *f = QApplication::focusWidget();
    if (f && isAncestorOf(f) && !p->isAncestorOf(f) && f != m_sommaire)
        p->vue()->setFocus();
    m_enregistrer.start();
}

void OngletPdf::presenter()
{
    for (PanneauPdf *p : std::as_const(m_panneaux))
        p->presenter(p == m_panneaux.first(), !doubleVue(), p == m_actif && m_coteActif, m_placeTrait);
}

// Un seul trait orange dans la fenêtre : celui de la vue qui reçoit les raccourcis.
void OngletPdf::definirCote(bool actif, bool trait)
{
    const bool change = actif != m_coteActif || trait != m_placeTrait;
    m_coteActif = actif;
    m_placeTrait = trait;
    if (change)
        presenter();
}

void OngletPdf::basculerDouble()
{
    if (doubleVue())
        fermerMoitie(m_actif == m_panneaux.first() ? m_panneaux.last() : m_panneaux.first());
    else
        dedoubler(m_actif->lecture());
}

void OngletPdf::montrerEnFace(const PdfDest &d)
{
    if (doubleVue()) {
        activer(m_actif == m_panneaux.first() ? m_panneaux.last() : m_panneaux.first());
        m_actif->retenir();
    } else {
        dedoubler(m_actif->lecture());
    }
    m_actif->allerADest(d);
}

void OngletPdf::dedoubler(const PositionLecture &position)
{
    PanneauPdf *avant = m_actif, *p = ajouterPanneau();
    p->appliquer(position, true);
    p->masquerOutils(m_outilsMasques);
    partager();
    activer(p);
    if (avant->estCharge())
        p->charger(avant->motDePasse());
    emit etatChange();
}

void OngletPdf::fermerMoitie(PanneauPdf *p)
{
    if (!doubleVue())
        return;
    const bool premier = p == m_panneaux.first();
    p->disconnect(this);
    m_panneaux.removeOne(p);
    PanneauPdf *reste = m_panneaux.first();
    if (premier)
        reste->accueillirSommaire(m_sommaire, m_largeurSommaire);
    m_actif = nullptr; // même si c'était déjà elle, elle est maintenant seule
    activer(reste);
    reste->vue()->setFocus();
    if (m_demande)
        reste->charger(p->motDePasse()); // si elle attendait encore l'autre
    p->hide();
    p->deleteLater(); // l'appel peut venir d'un de ses boutons
    m_part = 0.5;
    emit etatChange();
}

// Largeur prise par le sommaire dans la moitié gauche.
int OngletPdf::placeSommaire() const { return m_sommaire->isHidden() ? 0 : m_largeurSommaire + m_partage->handleWidth(); }

// Répartit la largeur entre les pages des deux moitiés, sommaire non compris.
void OngletPdf::partager()
{
    if (!doubleVue())
        return;
    m_aPartager = !isVisible(); // largeur pas encore connue
    const int gauche = largeurGauche(m_part);
    m_partage->setSizes({gauche, m_partage->width() - m_partage->handleWidth() - gauche});
}

int OngletPdf::largeurGauche(double part) const
{
    const int total = m_partage->width() - m_partage->handleWidth(), s = placeSommaire();
    return total - qRound((total - s) * (1 - part));
}

void OngletPdf::resizeEvent(QResizeEvent *) { partager(); }

void OngletPdf::showEvent(QShowEvent *)
{
    if (m_aPartager)
        QTimer::singleShot(0, this, &OngletPdf::partager);
}

QJsonObject OngletPdf::etatDouble() const
{
    if (!doubleVue())
        return {};
    return {{"gauche", Lecture::versJson(m_panneaux[0]->lecture())},
            {"droite", Lecture::versJson(m_panneaux[1]->lecture())},
            {"actif", moitieActive()},
            {"part", m_part}};
}

void OngletPdf::restaurerDouble(const QJsonObject &o)
{
    if (doubleVue() || o.isEmpty())
        return;
    m_part = std::clamp(o[u"part"].toDouble(0.5), 0.1, 0.9);
    m_actif->appliquer(Lecture::depuisJson(o[u"gauche"].toObject()), true);
    dedoubler(Lecture::depuisJson(o[u"droite"].toObject()));
    activer(m_panneaux[o[u"actif"].toInt() ? 1 : 0]);
}

// --- Le même PDF dans plusieurs onglets ---

QString OngletPdf::endroit() const
{
    if (!estCharge())
        return m_endroit;
    const int p = vue()->pageCourante();
    const QString e = vue()->infos().etiquettes.value(p);
    return tr("p. %1").arg(e.isEmpty() ? QString::number(p + 1) : e);
}

void OngletPdf::imiter(const Onglet &autre)
{
    const auto &x = static_cast<const OngletPdf &>(autre);
    m_motDePasse = x.motDePasse();
    m_actif->appliquer(x.m_actif->lecture(), true);
    m_endroit = x.endroit();
}

QJsonObject OngletPdf::etatCopie() const
{
    return {{"position", Lecture::versJson(m_actif->lecture())},
            {"double", etatDouble()},
            {"sommaire", m_sommaireVoulu},
            {"endroit", endroit()},
            {"lu", double(lu())}};
}

void OngletPdf::restaurerCopie(const QJsonObject &o)
{
    m_actif->appliquer(Lecture::depuisJson(o[u"position"].toObject()), true);
    restaurerDouble(o[u"double"].toObject());
    definirSommaireVoulu(o[u"sommaire"].toBool(true));
    m_endroit = o[u"endroit"].toString();
    reprendreLecture(qint64(o[u"lu"].toDouble()));
}

// --- Propriétés ---

void OngletPdf::montrerProprietes()
{
    const auto montrer = [this](const PdfProprietes &p) {
        auto *d = new Proprietes(m_chemin, window());
        const PdfInfos &i = vue()->infos();
        d->ajouter(tr("Titre :"), p.titre);
        d->ajouter(tr("Auteur :"), p.auteur);
        d->ajouter(tr("Sujet :"), p.sujet);
        d->ajouter(tr("Mots-clés :"), p.motsCles);
        if (i.nbPages() > 0) {
            d->ajouter(tr("Pages :"), QString::number(i.nbPages()));
            const bool pareilles = std::all_of(i.tailles.begin(), i.tailles.end(), [&](const QSizeF &t) { return Proprietes::format(t) == Proprietes::format(i.tailles.first()); });
            d->ajouter(tr("Format :"), pareilles ? Proprietes::format(i.tailles.first())
                                                 : tr("%1, page affichée").arg(Proprietes::format(i.tailles.value(vue()->pageCourante()))));
        }
        d->ajouter(tr("Créé :"), Proprietes::date(p.cree));
        QStringList logiciels{p.logiciel, p.producteur};
        logiciels.removeAll(QString());
        logiciels.removeDuplicates();
        d->ajouter(tr("Créé avec :"), logiciels.join(QStringLiteral(", ")));
        if (!p.version.isEmpty())
            d->ajouter(tr("Version :"), p.protege ? tr("PDF %1, chiffré").arg(p.version) : tr("PDF %1").arg(p.version));
        d->open();
    };
    if (!estCharge())
        return montrer({});
    connect(m_actif, &PanneauPdf::proprietes, this, montrer, Qt::SingleShotConnection);
    m_actif->demanderProprietes();
}

QString OngletPdf::motDePasse() const { return m_panneaux.first()->motDePasse(); }

// --- Vue active ---

PdfVue *OngletPdf::vue() const { return m_actif->vue(); }
bool OngletPdf::estCharge() const { return m_actif->estCharge(); }
void OngletPdf::allerADest(const PdfDest &d) { m_actif->allerADest(d); }
void OngletPdf::allerA(const PdfVue::Position &p) { m_actif->allerA(p); }
PdfVue::Position OngletPdf::position() const { return m_actif->position(); }
void OngletPdf::retenir() { m_actif->retenir(); }
void OngletPdf::precedent() { m_actif->precedent(); }
void OngletPdf::suivant() { m_actif->suivant(); }
bool OngletPdf::aPrecedent() const { return m_actif->aPrecedent(); }
bool OngletPdf::aSuivant() const { return m_actif->aSuivant(); }
void OngletPdf::ouvrirRecherche() { m_actif->ouvrirRecherche(); }
bool OngletPdf::fermerRecherche() { return m_actif->fermerRecherche(); }
void OngletPdf::resultat(bool avant) { m_actif->resultat(avant); }
void OngletPdf::montrerPassage(const QString &recherche, const QStringList &termes, int page) { m_actif->montrerPassage(recherche, termes, page); }
void OngletPdf::saisirPage() { m_actif->saisirPage(); }

void OngletPdf::masquerOutils(bool oui)
{
    m_outilsMasques = oui;
    for (PanneauPdf *p : std::as_const(m_panneaux))
        p->masquerOutils(oui);
}

// Pour la barre de progression de l'arborescence, et le titre de l'onglet.
void OngletPdf::noterAvancement()
{
    if (m_actif->estCharge())
        Fiches::instance().noter(m_chemin, m_actif->vue()->pageCourante(), m_actif->vue()->infos().nbPages(), lu());
    emit endroitChange();
}

void OngletPdf::enregistrerPosition()
{
    if (!m_actif->estCharge())
        return;
    if (lu()) { // sinon il a seulement été affiché, de l'autre côté
        PositionLecture p = m_actif->lecture();
        p.vu = QDateTime::fromMSecsSinceEpoch(lu());
        Lecture::ecrire(m_chemin, p);
    }
    if (doubleVue() || copie())
        emit etatChange();
}

int OngletPdf::trouverPage(const QString &saisie, const QStringList &etiquettes)
{
    const QString s = saisie.trimmed();
    if (s.isEmpty())
        return -1;
    const int i = int(etiquettes.indexOf(s));
    if (i >= 0)
        return i;
    for (int k = 0; k < etiquettes.size(); ++k)
        if (etiquettes[k].compare(s, Qt::CaseInsensitive) == 0)
            return k;
    bool ok = false;
    const int n = s.toInt(&ok);
    return ok && n >= 1 && n <= etiquettes.size() ? n - 1 : -1;
}

// --- Sommaire ---

bool OngletPdf::aSommaire() const { return m_aSommaire->isEnabled(); }
bool OngletPdf::sommaireMontre() const { return !m_sommaire->isHidden(); }

void OngletPdf::basculerSommaire()
{
    if (m_aSommaire->isEnabled())
        m_aSommaire->toggle();
}

void OngletPdf::definirSommaireVoulu(bool oui)
{
    m_sommaireVoulu = oui;
    if (m_aSommaire->isEnabled())
        m_aSommaire->setChecked(oui);
}

void OngletPdf::montrerSommaire(bool oui)
{
    m_sommaire->setVisible(oui);
    if (m_aSommaire->isEnabled()) { // sinon ce n'est pas un choix de l'utilisateur
        m_sommaireVoulu = oui;
        emit etatChange();
    }
    if (doubleVue()) { // il prend sa place aux deux moitiés
        partager();
        if (oui)
            m_panneaux.first()->elargirSommaire(m_largeurSommaire);
    }
}

void OngletPdf::remplirSommaire()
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
    const QStringList &etiquettes = m_panneaux.first()->vue()->infos().etiquettes;
    const auto ajouter = [&](auto &&soi, QTreeWidgetItem *parent, const QVector<PdfTitre> &titres) -> void {
        for (const PdfTitre &t : titres) {
            auto *i = new QTreeWidgetItem(parent, {t.texte, t.dest.page >= 0 && t.fichier.isEmpty() ? etiquettes.value(t.dest.page) : QString()});
            i->setToolTip(0, t.texte.toHtmlEscaped());
            i->setData(0, RoleDest, QVariant::fromValue(t.dest));
            i->setData(0, RoleFichier, t.fichier);
            i->setData(0, RoleAdresse, t.adresse);
            soi(soi, i, t.enfants);
            i->setExpanded(deplies.value(cle(i), t.ouvert));
        }
    };
    ajouter(ajouter, m_sommaire->invisibleRootItem(), m_panneaux.first()->vue()->infos().sommaire);
    const bool present = m_sommaire->topLevelItemCount() > 0;
    m_aSommaire->setEnabled(present); // d'abord : une version sans sommaire ne change pas le choix fait
    m_aSommaire->setChecked(present && m_sommaireVoulu);
    m_aSommaire->setToolTip(present ? tr("Sommaire (F9)") : tr("Ce PDF n'a pas de sommaire"));
    suivreSommaire(vue()->pageCourante());
    if (!deplies.isEmpty())
        m_sommaire->verticalScrollBar()->setValue(hauteur);
}

// Met en évidence le dernier titre commencé à la page affichée.
void OngletPdf::suivreSommaire(int page)
{
    QTreeWidgetItem *choix = nullptr;
    int mieux = -1;
    for (QTreeWidgetItemIterator i(m_sommaire); *i; ++i) {
        const int p = (*i)->data(0, RoleDest).value<PdfDest>().page;
        if (p >= 0 && p <= page && p >= mieux && (*i)->data(0, RoleFichier).toString().isEmpty()) {
            mieux = p;
            choix = *i;
        }
    }
    // Sans déplier : si le titre est caché, on montre son parent visible.
    for (auto *p = choix ? choix->parent() : nullptr; p; p = p->parent())
        if (!p->isExpanded())
            choix = p;
    m_sommaire->setCurrentItem(choix);
}
