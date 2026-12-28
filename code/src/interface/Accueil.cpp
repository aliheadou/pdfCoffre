#include "Accueil.h"
#include "Icones.h"
#include "Seance.h"
#include "Style.h"
#include "Theme.h"
#include "pdf/Vignettes.h"
#include "reglages/Lecture.h"
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QTextLayout>
#include <QToolButton>
#include <algorithm>
#include <utility>

namespace {
constexpr int PAGES_PAR_COFFRE = 3;

// Texte sur quelques lignes au plus, coupé par « … ».
void ecrireLignes(QPainter &g, const QRect &r, const QString &texte, int lignes)
{
    QTextOption o(Qt::AlignHCenter);
    o.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    const QFontMetrics m = g.fontMetrics();
    QTextLayout t(texte, g.font());
    t.setTextOption(o);
    t.beginLayout();
    for (int n = 0; n < lignes; ++n) {
        QTextLine l = t.createLine();
        if (!l.isValid())
            break;
        l.setLineWidth(r.width());
        const QRect ici(r.left(), r.top() + n * m.height(), r.width(), m.height());
        const bool derniere = n == lignes - 1;
        const QString s = texte.mid(l.textStart(), derniere ? -1 : l.textLength()).trimmed();
        g.drawText(ici, Qt::AlignHCenter | Qt::AlignVCenter, m.elidedText(s, Qt::ElideRight, r.width()));
    }
    t.endLayout();
}

QString vraiChemin(const QString &d)
{
    const QString c = QFileInfo(d).canonicalFilePath();
    return c.isEmpty() ? QDir::cleanPath(d) : c;
}
} // namespace

QString quand(const QDateTime &t, const QDateTime &maintenant)
{
    const qint64 j = t.date().daysTo(maintenant.date());
    const QString heure = t.time().toString(QStringLiteral("H:mm"));
    if (j == 0)
        return Accueil::tr("aujourd'hui à %1").arg(heure);
    if (j == 1)
        return Accueil::tr("hier à %1").arg(heure);
    if (j > 1 && j < 7)
        return Accueil::tr("il y a %1 jours").arg(j);
    return Accueil::tr("le %1").arg(QLocale(QLocale::French).toString(t.date(), t.date().day() == 1 ? QStringLiteral("d'er' MMMM yyyy") : QStringLiteral("d MMMM yyyy")));
}

// --- Carte ---

Carte::Carte(Genre genre, const QString &nom, const QString &detail, const QStringList &pdfs, QWidget *parent)
    : QAbstractButton(parent), m_genre(genre), m_detail(detail), m_pdfs(pdfs)
{
    setText(nom);
    setAccessibleDescription(detail);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::PointingHandCursor);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setAttribute(Qt::WA_Hover);
    resize(sizeHint());
}

QSize Carte::sizeHint() const
{
    const int h = fontMetrics().height();
    return m_genre == UnCoffre ? QSize(300, 158 + 2 * h) : QSize(150, 184 + 3 * h);
}

void Carte::definirImage(const QString &pdf, const QImage &image)
{
    if (image.isNull() || !m_pdfs.contains(pdf))
        return;
    m_images.insert(pdf, image);
    update();
}

bool Carte::event(QEvent *e)
{
    if (e->type() == QEvent::Enter || e->type() == QEvent::Leave || e->type() == QEvent::FocusIn || e->type() == QEvent::FocusOut)
        update();
    return QAbstractButton::event(e);
}

void Carte::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)
        click();
    else
        QAbstractButton::keyPressEvent(e);
}

void Carte::dessinerPage(QPainter &g, const QRect &cadre, const QString &pdf) const
{
    const QImage i = m_images.value(pdf);
    QSize t = i.isNull() ? QSize(210, 297) : i.size();
    t.scale(cadre.size(), Qt::KeepAspectRatio);
    const QRect r(cadre.left() + (cadre.width() - t.width()) / 2, cadre.bottom() + 1 - t.height(), t.width(), t.height());
    QColor trait = palette().color(QPalette::Text);
    trait.setAlphaF(0.3f);
    if (i.isNull()) { // en attente, protégé ou illisible
        g.fillRect(r, palette().color(QPalette::AlternateBase));
        g.setPen(trait);
        g.drawText(r, Qt::AlignCenter, QStringLiteral("PDF"));
    } else {
        g.drawImage(r, i);
    }
    g.setPen(trait);
    g.setBrush(Qt::NoBrush);
    g.drawRect(r.adjusted(0, 0, -1, -1));
}

void Carte::paintEvent(QPaintEvent *)
{
    QPainter g(this);
    g.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const bool vif = underMouse() || hasFocus();
    const Couleurs &c = Theme::couleurs();
    Style::arrondi(&g, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 9, isDown() ? c.choix : vif ? c.survol : c.cote, vif ? c.accent : c.trait, vif ? 2 : 1);
    const QColor encre = c.encre, discret = c.doux;
    QFont gras = font(), petit = font();
    gras.setBold(true);
    petit.setPointSizeF(petit.pointSizeF() * 0.85);
    const int h = fontMetrics().height();
    const QRect in = rect().adjusted(10, 10, -10, -10);

    if (m_genre == UnCoffre) {
        const QRect haut(in.left(), in.top(), in.width(), in.height() - 2 * h - 12);
        if (m_pdfs.isEmpty()) {
            g.setPen(discret);
            g.setFont(petit);
            g.drawText(haut, Qt::AlignCenter, tr("Aucun PDF lu pour l'instant"));
        }
        const int l = (haut.width() - 2 * 10) / PAGES_PAR_COFFRE;
        for (int k = 0; k < m_pdfs.size(); ++k)
            dessinerPage(g, QRect(haut.left() + k * (l + 10), haut.top(), l, haut.height()), m_pdfs[k]);
        g.setPen(encre);
        g.setFont(gras);
        const QRect l1(in.left(), in.bottom() + 1 - 2 * h, in.width(), h);
        g.drawText(l1, Qt::AlignVCenter, QFontMetrics(gras).elidedText(text(), Qt::ElideRight, l1.width()));
        g.setPen(discret);
        g.setFont(petit);
        g.drawText(l1.translated(0, h), Qt::AlignVCenter, QFontMetrics(petit).elidedText(m_detail, Qt::ElideRight, l1.width()));
        return;
    }
    dessinerPage(g, QRect(in.left(), in.top(), in.width(), in.height() - 3 * h - 6), m_pdfs.value(0));
    g.setPen(encre);
    g.setFont(font());
    ecrireLignes(g, QRect(in.left(), in.bottom() + 1 - 3 * h, in.width(), 2 * h), text(), 2);
    g.setPen(discret);
    g.setFont(petit);
    g.drawText(QRect(in.left(), in.bottom() + 1 - h, in.width(), h), Qt::AlignCenter, QFontMetrics(petit).elidedText(m_detail, Qt::ElideMiddle, in.width()));
}

// --- Grille : autant de cartes par rangée que la largeur le permet ---

class Grille : public QWidget
{
public:
    Grille(int rangees, QWidget *parent) : QWidget(parent), m_rangees(rangees) {}
    void remplir(const QVector<Carte *> &cartes)
    {
        for (Carte *c : std::as_const(m_cartes)) {
            c->hide();
            c->deleteLater(); // l'une d'elles peut être en train de signaler un clic
        }
        m_cartes = cartes;
        placer();
    }

protected:
    void resizeEvent(QResizeEvent *) override { placer(); }

private:
    void placer()
    {
        constexpr int ECART = 14;
        const QSize t = m_cartes.isEmpty() ? QSize(1, 0) : m_cartes[0]->sizeHint();
        const int colonnes = std::max(1, (width() + ECART) / (t.width() + ECART));
        int rangees = (int(m_cartes.size()) + colonnes - 1) / colonnes;
        if (m_rangees > 0)
            rangees = std::min(rangees, m_rangees);
        for (int i = 0; i < m_cartes.size(); ++i) {
            m_cartes[i]->setGeometry(QRect(QPoint(i % colonnes * (t.width() + ECART), i / colonnes * (t.height() + ECART)), t));
            m_cartes[i]->setVisible(i < rangees * colonnes);
        }
        setFixedHeight(rangees ? rangees * (t.height() + ECART) - ECART : 0);
    }

    int m_rangees; // 0 : sans limite
    QVector<Carte *> m_cartes;
};

// --- Accueil ---

Accueil::Accueil(QWidget *parent) : QWidget(parent), m_vignettes(new Vignettes(this))
{
    auto *defilement = new QScrollArea(this);
    defilement->setWidgetResizable(true);
    defilement->setFrameShape(QFrame::NoFrame);
    defilement->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    defilement->setFocusPolicy(Qt::NoFocus);
    defilement->viewport()->setBackgroundRole(QPalette::Base);
    auto *page = new QWidget(defilement);
    page->setBackgroundRole(QPalette::Base);
    defilement->setWidget(page);
    auto *dehors = new QVBoxLayout(this);
    dehors->setContentsMargins(0, 0, 0, 0);
    dehors->addWidget(defilement);

    const auto titre = [page](const QString &texte) {
        auto *t = new QLabel(texte, page);
        QFont f = t->font();
        f.setPointSizeF(f.pointSizeF() * 1.35);
        f.setBold(true);
        t->setFont(f);
        return t;
    };
    m_reprendre = new QPushButton(tr("Reprendre"), page);
    m_reprendre->setProperty(Style::ACCENT, true);
    m_resume = new QLabel(page);
    auto *nouveau = new QPushButton(tr("Nouveau coffre…"), page);
    auto *ouvrir = new QPushButton(tr("Ouvrir un PDF ou un markdown…"), page);
    m_resume->setForegroundRole(QPalette::PlaceholderText);
    for (auto *b : {m_reprendre, nouveau, ouvrir})
        b->setMinimumSize(b->sizeHint() + QSize(16, 2));
    connect(m_reprendre, &QPushButton::clicked, this, &Accueil::reprendre);
    connect(nouveau, &QPushButton::clicked, this, &Accueil::nouveauCoffre);
    connect(ouvrir, &QPushButton::clicked, this, &Accueil::ouvrirPdf);
    auto *actions = new QHBoxLayout;
    actions->setSpacing(10);
    actions->addWidget(m_reprendre);
    actions->addWidget(m_resume);
    actions->addStretch(1);
    actions->addWidget(nouveau);
    actions->addWidget(ouvrir);
    auto *apparence = boutonOutil("apparence", tr("Apparence : interface claire ou sombre, pages inversées"), page);
    apparence->setMenu(Theme::menu(apparence));
    apparence->setPopupMode(QToolButton::InstantPopup);
    actions->addWidget(apparence);

    m_sansCoffre = new QLabel(tr("Aucun coffre pour l'instant. Un coffre réunit des dossiers de PDF, sans rien y déplacer ni y écrire."), page);
    m_sansCoffre->setWordWrap(true);
    m_grilleCoffres = new Grille(0, page);
    m_titreRecents = titre(tr("PDF récents"));
    m_grilleRecents = new Grille(1, page);

    auto *l = new QVBoxLayout(page);
    l->setContentsMargins(28, 22, 28, 28);
    l->setSpacing(12);
    l->addLayout(actions);
    l->addSpacing(8);
    l->addWidget(titre(tr("Coffres")));
    l->addWidget(m_sansCoffre);
    l->addWidget(m_grilleCoffres);
    l->addSpacing(12);
    l->addWidget(m_titreRecents);
    l->addWidget(m_grilleRecents);
    l->addStretch(1);

    connect(m_vignettes, &Vignettes::prete, this, [this](const QString &pdf, const QImage &image) {
        for (Carte *c : m_coffres + m_recents)
            c->definirImage(pdf, image);
    });
}

void Accueil::rafraichir()
{
    majReprise();
    const auto lus = Lecture::recents();
    struct Fiche { QString nom, detail, aide; QStringList pdfs; QString cible; };
    QVector<Fiche> coffres, recents;
    QHash<QString, bool> present; // un même fichier peut être regardé pour plusieurs coffres
    const auto existe = [&](const QString &f) {
        auto i = present.find(f);
        return i != present.end() ? *i : *present.insert(f, QFileInfo(f).isFile());
    };
    for (const Coffre &c : Coffres::lister()) {
        QStringList racines, pages;
        for (const QString &d : c.dossiers)
            racines << vraiChemin(d) + u'/';
        for (const auto &lu : lus) {
            if (pages.size() == PAGES_PAR_COFFRE)
                break;
            if (std::any_of(racines.begin(), racines.end(), [&](const QString &r) { return lu.first.startsWith(r); }) && existe(lu.first))
                pages << lu.first;
        }
        const QString nb = c.dossiers.size() == 1 ? tr("1 dossier") : tr("%1 dossiers").arg(c.dossiers.size());
        coffres.append({c.nom, tr("%1 · %2").arg(nb, c.ouvert.isValid() ? tr("ouvert %1").arg(quand(c.ouvert)) : tr("jamais ouvert")),
                        c.dossiers.join(u'\n'), pages, c.id});
    }
    for (const auto &[chemin, vu] : lus) {
        if (recents.size() == MAX_RECENTS)
            break;
        const QFileInfo f(chemin);
        if (existe(chemin))
            recents.append({f.completeBaseName(), f.dir().dirName(), tr("%1\nLu %2").arg(chemin, quand(vu)), {chemin}, chemin});
    }

    QStringList etat;
    for (const auto *l : {&coffres, &recents}) {
        for (const Fiche &f : *l)
            etat << f.cible << f.nom << f.detail << f.aide << f.pdfs;
        etat << QString();
    }
    if (etat != m_etat) {
        m_etat = etat;
        m_demandes.clear();
        const auto creer = [this](Carte::Genre g, const Fiche &f, Grille *parent) {
            auto *c = new Carte(g, f.nom, f.detail, f.pdfs, parent);
            c->setToolTip(f.aide.toHtmlEscaped().replace(u'\n', QStringLiteral("<br>")));
            return c;
        };
        m_coffres.clear();
        for (const Fiche &f : std::as_const(coffres)) {
            auto *c = creer(Carte::UnCoffre, f, m_grilleCoffres);
            m_coffres << c;
            connect(c, &Carte::clicked, this, [this, id = f.cible] { emit coffreChoisi(id); });
            connect(c, &QWidget::customContextMenuRequested, this, [this, c, id = f.cible](const QPoint &p) {
                auto *m = new QMenu(this);
                m->setAttribute(Qt::WA_DeleteOnClose);
                m->addAction(tr("Ouvrir"), this, [this, id] { emit coffreChoisi(id); });
                m->addAction(tr("Reprendre à zéro"), this, [this, id] { emit reprendreAZero(id); });
                m->addSeparator();
                m->addAction(tr("Renommer…"), this, [this, id] { emit renommer(id); });
                m->addAction(tr("Modifier…"), this, [this, id] { emit modifier(id); });
                m->addAction(tr("Retirer…"), this, [this, id] { emit retirer(id); });
                m->popup(c->mapToGlobal(p));
            });
        }
        m_recents.clear();
        for (const Fiche &f : std::as_const(recents)) {
            auto *c = creer(Carte::UnPdf, f, m_grilleRecents);
            m_recents << c;
            connect(c, &Carte::clicked, this, [this, chemin = f.cible] { emit pdfChoisi(chemin); });
            connect(c, &QWidget::customContextMenuRequested, this, [this, c, chemin = f.cible](const QPoint &p) {
                auto *m = new QMenu(this);
                m->setAttribute(Qt::WA_DeleteOnClose);
                m->addAction(tr("Ouvrir"), this, [this, chemin] { emit pdfChoisi(chemin); });
                m->addAction(tr("Ouvrir le dossier qui le contient"), this, [this, chemin] { emit montrer(QFileInfo(chemin).path()); });
                m->popup(c->mapToGlobal(p));
            });
        }
        m_grilleCoffres->remplir(m_coffres);
        m_grilleRecents->remplir(m_recents);
        m_sansCoffre->setVisible(m_coffres.isEmpty());
        m_titreRecents->setVisible(!m_recents.isEmpty());
    }
    demanderVignettes();
}

void Accueil::demanderVignettes()
{
    if (!isVisible())
        return;
    for (const Carte *c : m_coffres + m_recents)
        for (const QString &p : c->pdfs())
            if (!m_demandes.contains(p)) {
                m_demandes.insert(p);
                m_vignettes->demander(p);
            }
}

void Accueil::majReprise()
{
    int coffres = 0, pdfs = 0;
    QStringList aide;
    for (const EtatFenetre &e : Seance::instance().precedente()) {
        const auto c = e.coffre.isEmpty() ? std::nullopt : Coffres::trouver(e.coffre);
        if (c) {
            ++coffres;
            aide << c->nom;
        }
        for (const QString &o : e.onglets) {
            ++pdfs;
            aide << QStringLiteral("  • ") + QFileInfo(o).completeBaseName();
        }
    }
    QStringList resume;
    if (coffres)
        resume << (coffres == 1 ? tr("1 coffre") : tr("%1 coffres").arg(coffres));
    if (pdfs)
        resume << tr("%1 PDF").arg(pdfs);
    m_reprendre->setVisible(!resume.isEmpty());
    m_resume->setVisible(!resume.isEmpty());
    m_resume->setText(resume.join(QStringLiteral(", ")));
    m_reprendre->setToolTip(tr("Rouvre ce qui était ouvert la dernière fois :") .toHtmlEscaped() + QStringLiteral("<br>")
                            + aide.mid(0, 20).join(u'\n').toHtmlEscaped().replace(u'\n', QStringLiteral("<br>")));
}

void Accueil::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    rafraichir();
}

void Accueil::hideEvent(QHideEvent *e)
{
    m_vignettes->abandonner(); // ne ralentit pas la lecture
    m_demandes.clear();
    QWidget::hideEvent(e);
}

bool Accueil::event(QEvent *e)
{
    if (e->type() == QEvent::WindowActivate && isVisible())
        rafraichir(); // une autre fenêtre a pu changer les coffres ou lire un PDF
    return QWidget::event(e);
}
