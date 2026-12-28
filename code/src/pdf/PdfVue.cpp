#include "PdfVue.h"
#include "Apercu.h"
#include "PdfTravail.h"
#include <QApplication>
#include <QClipboard>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QToolTip>
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr int MARGE = 12; // sur les côtés
constexpr int MARGE_V = 18; // au-dessus, en dessous et entre les pages
const QColor AUTOUR_INVERSE(52, 52, 56);
constexpr int ECART = 4; // entre deux pages côte à côte
constexpr double ZOOM_MIN = 0.1, ZOOM_MAX = 8;
constexpr double POINTS_VERS_PIXELS = 96.0 / 72.0;
constexpr qint64 PIXELS_PAGE_ENTIERE = 12'000'000; // au-delà, seule la zone visible est rendue
constexpr qsizetype MEMOIRE_MAX = 256 * 1024 * 1024;
}

PdfVue::PdfVue(PdfTravail *travail, QWidget *parent) : QAbstractScrollArea(parent), m_travail(travail), m_apercu(new Apercu(travail, this))
{
    setFrameShape(QFrame::NoFrame);
    viewport()->setMouseTracking(true);
    viewport()->setBackgroundRole(QPalette::Mid);
    viewport()->setCursor(Qt::ArrowCursor);
    setFocusPolicy(Qt::StrongFocus);
    verticalScrollBar()->setSingleStep(50);
    horizontalScrollBar()->setSingleStep(50);

    connect(travail, &PdfTravail::renduPret, this, [this](const PdfRendu &d, const QImage &image) {
        if (d.page >= m_infos.nbPages() || d.rotation != m_rotation || d.inverse != m_inverse || image.isNull())
            return;
        m_rendus[d.page] = {image, d.echelle, d.zone, d.inverse};
        viewport()->update();
    });
    connect(travail, &PdfTravail::liensPrets, this, [this](int page, const QVector<PdfLien> &l) { m_liens[page] = l; });
    connect(travail, &PdfTravail::motsPrets, this, [this](int page, const QVector<PdfMot> &m) {
        m_mots[page] = m;
        viewport()->update();
        if (m_copie && page == m_copie->page)
            poursuivreCopie();
    });
    connect(travail, &PdfTravail::trouve, this, [this](int numero, int page, const QVector<QRectF> &zones) {
        if (numero != m_numero)
            return;
        m_resultats[page] = zones;
        m_nbResultats += int(zones.size());
        if (m_attendPremier) {
            m_attendPremier = false;
            m_resPage = page;
            m_resIndice = 0;
            emit vaSauter();
            montrerResultat();
        } else if (m_resPage < 0 && page == m_ancienPage) {
            m_resPage = page;
            m_resIndice = std::min(m_ancienIndice, int(zones.size()) - 1);
            if (std::exchange(m_aMontrer, false))
                montrerResultat();
        }
        viewport()->update();
        emit rechercheChangee(m_finie);
    });
    connect(travail, &PdfTravail::rechercheFinie, this, [this](int numero) {
        if (numero != m_numero)
            return;
        m_finie = true;
        m_aMontrer = false;
        if (m_resPage < 0 && !m_resultats.isEmpty()) { // l'ancien résultat n'existe plus
            auto i = m_resultats.lowerBound(m_ancienPage);
            m_resPage = i == m_resultats.end() ? m_resultats.firstKey() : i.key();
            m_resIndice = 0;
            viewport()->update();
        }
        emit rechercheChangee(true);
    });

    m_defilement.setInterval(30);
    connect(&m_defilement, &QTimer::timeout, this, [this] {
        const QPoint p = viewport()->mapFromGlobal(QCursor::pos());
        int d = 0;
        if (p.y() < 0)
            d = p.y();
        else if (p.y() > viewport()->height())
            d = p.y() - viewport()->height();
        if (d) {
            verticalScrollBar()->setValue(verticalScrollBar()->value() + std::clamp(d, -80, 80));
            etendreSelection(p);
        }
    });
}

void PdfVue::definirDocument(const PdfInfos &infos)
{
    m_infos = infos;
    m_rendus.clear();
    m_liens.clear();
    m_liensDemandes.clear();
    m_mots.clear();
    m_motsDemandes.clear();
    m_debut = m_bout = {};
    arreterCopie();
    m_derniere = m_visee = -1;
    m_rangee = 0;
    disposer();
    appliquerMode();
    surveiller();
}

void PdfVue::remplacerDocument(const PdfInfos &infos)
{
    Position p = position();
    const bool tenue = pageTenue();
    if (m_perdue && p == m_faute)
        p = *m_perdue; // rien n'a bougé depuis : la page est peut-être revenue
    m_perdue.reset();
    const int x = horizontalScrollBar()->value();

    m_infos = infos;
    // Les images restent affichées jusqu'à l'arrivée des nouvelles.
    m_rendus.removeIf([&](const auto &r) { return r.key() >= infos.nbPages(); });
    for (Rendu &r : m_rendus)
        r.perime = true;
    m_liens.clear();
    m_liensDemandes.clear();
    m_mots.clear();
    m_motsDemandes.clear();
    m_debut = m_bout = {};
    m_bouton = m_glisse = false;
    arreterCopie();
    m_defilement.stop();
    m_derniere = m_visee = -1;
    disposer();
    placer(p, tenue); // d'abord : le zoom automatique dépend de la page
    appliquerMode();
    placer(p, tenue);
    horizontalScrollBar()->setValue(x);
    if (p.page >= infos.nbPages()) {
        m_perdue = p;
        m_faute = position();
    }

    if (!m_termes.isEmpty()) { // sans se déplacer
        const bool attend = m_attendPremier && !m_finie;
        const int page = m_resPage, indice = m_resIndice;
        lancerRecherche(position().page);
        m_attendPremier = attend;
        m_ancienPage = std::max(page, 0);
        m_ancienIndice = std::max(indice, 0);
    }
}

double PdfVue::echelle() const { return m_zoom * POINTS_VERS_PIXELS; }

QSizeF PdfVue::taille(int page) const
{
    const QSizeF t = m_infos.tailles[page];
    return m_rotation % 2 ? t.transposed() : t;
}

double PdfVue::largeurColonne() const
{
    double l = 0;
    for (int p = 0; p < m_infos.nbPages(); ++p)
        l = std::max(l, taille(p).width());
    return l;
}

int PdfVue::rangeeDe(int page) const { return !m_deux ? page : m_impaireGauche ? page / 2 : (page + 1) / 2; }

// Calcule la place de chaque page, à l'échelle actuelle.
void PdfVue::disposer()
{
    m_disposition = true;
    const int n = m_infos.nbPages();
    const QSize v = viewport()->size();
    m_rangees.clear();
    m_hauts.resize(n);
    m_gauches.resize(n);
    m_valeurVisee = -1;
    const double colonne = largeurColonne() * echelle();
    m_largeur = (m_deux ? 2 * colonne + ECART : colonne) + 2 * MARGE;
    m_rangee = n ? std::clamp(m_rangee, 0, rangeeDe(n - 1)) : 0;

    double y = MARGE_V;
    m_hauteur = 0;
    for (int p = 0; p < n;) {
        const bool seuleADroite = m_deux && !m_impaireGauche && p == 0;
        Rangee r;
        r.premiere = p;
        r.derniere = m_deux && !seuleADroite && p + 1 < n ? p + 1 : p;
        for (int q = r.premiere; q <= r.derniere; ++q)
            r.hauteur = std::max(r.hauteur, std::round(taille(q).height() * echelle()));
        r.y = m_continu ? y : std::max(double(MARGE_V), std::floor((v.height() - r.hauteur) / 2));
        for (int q = r.premiere; q <= r.derniere; ++q) {
            const QSizeF t = taille(q) * echelle();
            m_hauts[q] = r.y + std::floor((r.hauteur - std::round(t.height())) / 2);
            m_gauches[q] = !m_deux ? -t.width() / 2 : (q > r.premiere || seuleADroite) ? ECART / 2.0 : -ECART / 2.0 - t.width();
        }
        y += r.hauteur + MARGE_V;
        if (m_continu)
            m_hauteur = y;
        else if (int(m_rangees.size()) == m_rangee)
            m_hauteur = r.y + r.hauteur + MARGE_V;
        m_rangees.append(r);
        p = r.derniere + 1;
    }
    verticalScrollBar()->setPageStep(v.height());
    verticalScrollBar()->setRange(0, std::max(0, int(m_hauteur) - v.height()));
    horizontalScrollBar()->setPageStep(v.width());
    horizontalScrollBar()->setRange(0, std::max(0, int(m_largeur) - v.width()));
    m_disposition = false;
    viewport()->update();
}

double PdfVue::zoomDuMode(int largeur) const
{
    const int page = pageCourante();
    const double marges = 2 * MARGE + (m_deux ? ECART : 0);
    double z = (largeur - marges) / (largeurColonne() * (m_deux ? 2 : 1) * POINTS_VERS_PIXELS);
    // Automatique, comme Evince : largeur en portrait, page entière en paysage.
    if (m_mode == PageEntiere || (m_mode == Automatique && taille(page).width() > taille(page).height())) {
        double h = 0;
        const Rangee r = m_rangees[rangeeDe(page)];
        for (int q = r.premiere; q <= r.derniere; ++q)
            h = std::max(h, taille(q).height());
        z = std::min(z, (viewport()->height() - 2 * MARGE_V) / (h * POINTS_VERS_PIXELS));
    }
    return std::clamp(z, ZOOM_MIN, ZOOM_MAX);
}

bool PdfVue::deborde(double zoom) const
{
    const int place = viewport()->height();
    double y = MARGE_V;
    for (int i = m_continu ? 0 : m_rangee; i < m_rangees.size() && y <= place; ++i) {
        double h = 0;
        for (int q = m_rangees[i].premiere; q <= m_rangees[i].derniere; ++q)
            h = std::max(h, std::round(taille(q).height() * zoom * POINTS_VERS_PIXELS));
        y += h + MARGE_V;
        if (!m_continu)
            break;
    }
    return y > place;
}

void PdfVue::appliquerMode()
{
    if (m_infos.tailles.isEmpty() || m_mode == Libre)
        return;
    double z = zoomDuMode(viewport()->width());
    // Quand tout tient à peine en hauteur, la barre de défilement rétrécit la page,
    // devient inutile, disparaît, la page s'élargit, et ainsi de suite sans fin.
    // Alors la page garde la largeur qu'elle a avec la barre, sans la barre.
    if (viewport()->width() >= maximumViewportSize().width() && deborde(z))
        if (const double etroit = zoomDuMode(viewport()->width() - verticalScrollBar()->sizeHint().width()); !deborde(etroit))
            z = etroit;
    if (std::abs(z - m_zoom) < 1e-6)
        return;
    const Position p = position();
    const bool tenue = pageTenue();
    m_zoom = z;
    disposer();
    placer(p, tenue);
    emit zoomChange();
}

template<typename F> void PdfVue::changerVue(F &&f)
{
    const Position p = position();
    const bool tenue = pageTenue();
    f();
    disposer();
    placer(p, tenue);
    appliquerMode();
    emit zoomChange();
}

void PdfVue::definirDeuxPages(bool oui) { changerVue([&] { m_deux = oui; }); }
void PdfVue::definirImpaireGauche(bool oui) { changerVue([&] { m_impaireGauche = oui; }); }
void PdfVue::definirContinu(bool oui) { changerVue([&] { m_continu = oui; }); }

void PdfVue::definirRotation(int quarts)
{
    const int page = pageCourante();
    changerVue([&] {
        m_rotation = ((quarts % 4) + 4) % 4;
        m_rendus.clear();
    });
    if (!m_infos.tailles.isEmpty())
        allerA({page, 0});
}

void PdfVue::definirInverse(bool oui)
{
    if (oui == m_inverse)
        return;
    m_inverse = oui;
    setProperty("fond", oui ? QVariant(AUTOUR_INVERSE) : QVariant()); // pour les barres de défilement
    verticalScrollBar()->update();
    horizontalScrollBar()->update();
    viewport()->update(); // l'ancien rendu reste affiché jusqu'au nouveau
}

void PdfVue::changerZoom(double z, QPoint ancre)
{
    z = std::clamp(z, ZOOM_MIN, ZOOM_MAX);
    m_mode = Libre;
    if (!m_infos.tailles.isEmpty()) {
        const int page = pageSous(ancre);
        const QRect avant = rectPage(page);
        const double fx = double(ancre.x() - avant.x()) / avant.width();
        const double fy = double(ancre.y() - avant.y()) / avant.height();
        m_zoom = z;
        disposer();
        const QRect apres = rectPage(page);
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() + qRound(apres.x() + fx * apres.width()) - ancre.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() + qRound(apres.y() + fy * apres.height()) - ancre.y());
    } else {
        m_zoom = z;
    }
    emit zoomChange();
    surveiller();
}

void PdfVue::definirZoom(double z) { changerZoom(z, viewport()->rect().center()); }

void PdfVue::definirMode(Mode mode)
{
    m_mode = mode;
    appliquerMode();
    if (mode == PageEntiere && !m_infos.tailles.isEmpty())
        allerA({pageCourante(), 0});
    emit zoomChange();
}

void PdfVue::zoomer(bool plus) { definirZoom(m_zoom * (plus ? 1.15 : 1 / 1.15)); }

int PdfVue::rangeeA(int y) const
{
    if (!m_continu)
        return m_rangee;
    const auto i = std::upper_bound(m_rangees.begin(), m_rangees.end(), double(y), [](double v, const Rangee &r) { return v < r.y; });
    return std::max(0, int(i - m_rangees.begin()) - 1);
}

double PdfVue::centre() const
{
    return std::max(int(m_largeur), viewport()->width()) / 2 - horizontalScrollBar()->value();
}

int PdfVue::pageSous(QPoint p) const
{
    const Rangee &r = m_rangees[rangeeA(p.y() + verticalScrollBar()->value())];
    return p.x() >= centre() ? r.derniere : r.premiere;
}

QRect PdfVue::rectPage(int page) const
{
    const QSizeF t = taille(page) * echelle();
    return QRect(int(std::floor(centre() + m_gauches[page])), int(m_hauts[page]) - verticalScrollBar()->value(), qRound(t.width()),
                 qRound(t.height()));
}

// Passage entre les coordonnées du PDF (points, page non tournée) et l'écran.
QRectF PdfVue::versEcran(int page, const QRectF &z) const
{
    const QSizeF t = m_infos.tailles[page];
    QRectF r = z;
    if (m_rotation == 1)
        r = QRectF(t.height() - z.bottom(), z.left(), z.height(), z.width());
    else if (m_rotation == 2)
        r = QRectF(t.width() - z.right(), t.height() - z.bottom(), z.width(), z.height());
    else if (m_rotation == 3)
        r = QRectF(z.top(), t.width() - z.right(), z.height(), z.width());
    const QPoint o = rectPage(page).topLeft();
    const double e = echelle();
    return QRectF(o.x() + r.x() * e, o.y() + r.y() * e, r.width() * e, r.height() * e);
}

QPointF PdfVue::versPoints(int page, QPoint ecran) const
{
    const QSizeF t = m_infos.tailles[page];
    const QPointF q = QPointF(ecran - rectPage(page).topLeft()) / echelle();
    switch (m_rotation) {
    case 1: return {q.y(), t.height() - q.x()};
    case 2: return {t.width() - q.x(), t.height() - q.y()};
    case 3: return {t.width() - q.y(), q.x()};
    default: return q;
    }
}

int PdfVue::pageCourante() const
{
    if (m_infos.tailles.isEmpty())
        return 0;
    const auto *b = verticalScrollBar();
    if (pageTenue())
        return m_visee;
    // En bas du document, la dernière page peut ne jamais atteindre le haut.
    const bool enBas = b->maximum() > 0 && b->value() == b->maximum();
    const int r = rangeeA(b->value() + (enBas ? viewport()->height() - MARGE_V - 1 : viewport()->height() / 3));
    return m_visee >= 0 && rangeeDe(m_visee) == r ? m_visee : m_rangees[r].premiere;
}

PdfVue::Position PdfVue::position() const
{
    if (m_infos.tailles.isEmpty())
        return {};
    const int y = verticalScrollBar()->value();
    // Rien n'a bougé depuis la demande : la rendre telle quelle, même si la fin
    // du document empêche cette page d'atteindre le haut de la fenêtre.
    if (m_visee >= 0 && m_visee < m_infos.nbPages() && y == m_valeurVisee)
        return {m_visee, m_decalageVise};
    const int r = rangeeA(y + MARGE_V);
    const int page = m_visee >= 0 && rangeeDe(m_visee) == r ? m_visee : m_rangees[r].premiere;
    return {page, (y + MARGE_V - m_hauts[page]) / (taille(page).height() * echelle())};
}

bool PdfVue::pageTenue() const
{
    return m_demandee && m_visee >= 0 && m_visee < m_infos.nbPages() && verticalScrollBar()->value() == m_valeurVisee;
}

void PdfVue::allerA(const Position &p) { placer(p, true); }

void PdfVue::placer(const Position &p, bool demandee)
{
    if (m_infos.tailles.isEmpty())
        return;
    const int page = std::clamp(p.page, 0, m_infos.nbPages() - 1);
    if (!m_continu && rangeeDe(page) != m_rangee) {
        m_rangee = rangeeDe(page);
        disposer();
    }
    m_visee = page;
    verticalScrollBar()->setValue(qRound(m_hauts[page] - MARGE_V + p.decalage * taille(page).height() * echelle()));
    m_valeurVisee = verticalScrollBar()->value();
    m_decalageVise = p.decalage;
    m_demandee = demandee;
    surveiller();
}

void PdfVue::allerADest(const PdfDest &d)
{
    if (d.page >= 0)
        allerA({d.page, m_rotation ? 0 : std::clamp(d.haut, 0.0, 1.0)});
}

void PdfVue::changerPage(int rangees)
{
    if (m_rangees.isEmpty())
        return;
    const int r = std::clamp(rangeeDe(pageCourante()) + rangees, 0, int(m_rangees.size()) - 1);
    allerA({m_rangees[r].premiere, 0});
}

void PdfVue::bordDocument(bool debut)
{
    if (m_infos.tailles.isEmpty())
        return;
    emit vaSauter();
    allerA({debut ? 0 : m_infos.nbPages() - 1, 0});
    verticalScrollBar()->setValue(debut ? 0 : verticalScrollBar()->maximum());
}

void PdfVue::defiler(int dx, int dy)
{
    auto *v = verticalScrollBar();
    if (dx)
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() + dx);
    if (!dy)
        return;
    if (!m_continu && v->value() == (dy > 0 ? v->maximum() : v->minimum())) {
        const int r = m_rangee + (dy > 0 ? 1 : -1);
        if (r >= 0 && r < m_rangees.size()) {
            allerA({m_rangees[r].premiere, 0});
            if (dy < 0)
                v->setValue(v->maximum());
        }
        return;
    }
    v->setValue(v->value() + dy);
}

void PdfVue::surveiller()
{
    if (m_disposition || m_infos.tailles.isEmpty())
        return;
    const int p = pageCourante();
    if (p != m_derniere) {
        m_derniere = p;
        emit pageChangee(p);
    }
    viewport()->update();
}

void PdfVue::scrollContentsBy(int, int)
{
    m_apercu->cacher(); // le lien n'est plus sous la souris
    surveiller();
}

void PdfVue::resizeEvent(QResizeEvent *)
{
    const Position p = position();
    const bool tenue = pageTenue();
    disposer();
    placer(p, tenue);
    appliquerMode();
}

// Demande au fil de travail ce qui manque pour les pages visibles et voisines.
void PdfVue::demander()
{
    const int premiere = m_rangees[rangeeA(verticalScrollBar()->value())].premiere;
    const int derniere = m_rangees[rangeeA(verticalScrollBar()->value() + viewport()->height())].derniere;
    const double e = echelle() * devicePixelRatioF();
    QVector<PdfRendu> d;
    const auto ajouter = [&](int page, bool visible) {
        if (page < 0 || page >= m_infos.nbPages())
            return;
        const QSizeF t = taille(page) * e;
        const QRect entiere(0, 0, std::max(1, qRound(t.width())), std::max(1, qRound(t.height())));
        QRect zone = entiere;
        const auto r = m_rendus.constFind(page);
        const bool memeEchelle = r != m_rendus.constEnd() && !r->perime && qFuzzyCompare(r->echelle, e) && r->inverse == m_inverse;
        if (qint64(entiere.width()) * entiere.height() > PIXELS_PAGE_ENTIERE) {
            if (!visible)
                return;
            const double dpr = devicePixelRatioF();
            const QRect v = viewport()->rect().translated(-rectPage(page).topLeft());
            const QRect vue = QRect(QPoint(int(v.left() * dpr), int(v.top() * dpr)), v.size() * dpr) & entiere;
            if (vue.isEmpty() || (memeEchelle && r->zone.contains(vue)))
                return;
            const int mx = vue.width() / 4, my = vue.height() / 4;
            zone = vue.adjusted(-mx, -my, mx, my) & entiere;
        } else if (memeEchelle && r->zone == entiere) {
            return;
        }
        d.append({page, e, zone, m_rotation, m_inverse});
    };
    for (int p = premiere; p <= derniere; ++p)
        ajouter(p, true);
    for (int i = 1; i <= (m_deux ? 2 : 1); ++i) {
        ajouter(derniere + i, false);
        ajouter(premiere - i, false);
    }
    m_travail->demanderRendus(d);

    for (int p = premiere; p <= derniere; ++p) {
        if (!m_liensDemandes.contains(p)) {
            m_liensDemandes.insert(p);
            m_travail->demanderLiens(p);
        }
        demanderMots(p);
    }
    nettoyer(premiere, derniere);
}

void PdfVue::demanderMots(int page)
{
    if (!m_motsDemandes.contains(page)) {
        m_motsDemandes.insert(page);
        m_travail->demanderMots(page);
    }
}

qsizetype PdfVue::memoireImages() const
{
    qsizetype t = 0;
    for (const Rendu &r : m_rendus)
        t += r.image.sizeInBytes();
    return t;
}

bool PdfVue::pageRendue(int page) const
{
    const auto r = m_rendus.constFind(page);
    return r != m_rendus.constEnd() && !r->perime && qFuzzyCompare(r->echelle, echelle() * devicePixelRatioF());
}

void PdfVue::nettoyer(int premiere, int derniere)
{
    const auto distance = [&](int p) { return p < premiere ? premiere - p : p > derniere ? p - derniere : 0; };
    qsizetype total = memoireImages();
    while (total > MEMOIRE_MAX) {
        int loin = -1;
        for (auto i = m_rendus.constBegin(); i != m_rendus.constEnd(); ++i)
            if (distance(i.key()) > 0 && (loin < 0 || distance(i.key()) > distance(loin)))
                loin = i.key();
        if (loin < 0)
            break;
        total -= m_rendus.take(loin).image.sizeInBytes();
    }
    // Le texte des pages lointaines est aussi oublié, sauf s'il est sélectionné à la souris.
    if (m_mots.size() > 200) {
        const bool toute = m_bout.mot == FIN;
        const auto [a, b] = std::minmax(m_debut.page, m_bout.page);
        for (const int p : m_mots.keys()) {
            if (distance(p) > 20 && (toute || p < a || p > b)) {
                m_mots.remove(p);
                m_motsDemandes.remove(p);
            }
        }
    }
}

void PdfVue::paintEvent(QPaintEvent *)
{
    QPainter g(viewport());
    // Autour de pages noires, un gris qui les laisse voir sans éblouir.
    g.fillRect(viewport()->rect(), m_inverse ? AUTOUR_INVERSE : palette().color(QPalette::Mid));
    if (m_infos.tailles.isEmpty())
        return;
    g.setRenderHint(QPainter::SmoothPixmapTransform);
    const double dpr = devicePixelRatioF();
    const int premiere = m_rangees[rangeeA(verticalScrollBar()->value())].premiere;
    const int derniere = m_rangees[rangeeA(verticalScrollBar()->value() + viewport()->height())].derniere;
    for (int p = premiere; p <= derniere; ++p) {
        const QRect r = rectPage(p);
        g.fillRect(r, m_inverse ? Qt::black : Qt::white);
        const auto i = m_rendus.constFind(p);
        if (i != m_rendus.constEnd()) {
            const double k = echelle() / i->echelle; // 1/dpr si le rendu est à jour
            g.setClipRect(r); // l'image est arrondie au pixel supérieur
            if (std::abs(k * dpr - 1) < 1e-9 && i->zone.topLeft().isNull() && dpr == 1)
                g.drawImage(r.topLeft(), i->image);
            else
                g.drawImage(QRectF(r.x() + i->zone.x() * k, r.y() + i->zone.y() * k, i->zone.width() * k, i->zone.height() * k), i->image);
            g.setClipping(false);
        }
        const auto res = m_resultats.constFind(p);
        if (res != m_resultats.constEnd())
            for (int n = 0; n < res->size(); ++n)
                g.fillRect(versEcran(p, res->at(n)).adjusted(-1, -1, 1, 1),
                           p == m_resPage && n == m_resIndice ? QColor(255, 120, 0, 130) : QColor(255, 220, 0, 100));
        for (const QRectF &z : zonesSelection(p))
            g.fillRect(versEcran(p, z), QColor(60, 130, 230, m_inverse ? 140 : 90));
    }
    demander();
}

void PdfVue::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        if (e->angleDelta().y())
            changerZoom(m_zoom * std::pow(1.15, e->angleDelta().y() / 120.0), e->position().toPoint());
        e->accept();
        return;
    }
    if (!e->pixelDelta().isNull()) { // pavé tactile
        defiler(-e->pixelDelta().x(), -e->pixelDelta().y());
        e->accept();
        return;
    }
    if (!m_continu && e->angleDelta().y() && !(e->modifiers() & (Qt::ShiftModifier | Qt::AltModifier))) {
        defiler(0, -e->angleDelta().y() * 3 * verticalScrollBar()->singleStep() / 120);
        e->accept();
        return;
    }
    QAbstractScrollArea::wheelEvent(e);
}

// --- Liens et sélection ---

const PdfLien *PdfVue::lienSous(QPoint pt) const
{
    if (m_infos.tailles.isEmpty())
        return nullptr;
    const int p = pageSous(pt);
    const auto l = m_liens.constFind(p);
    if (!rectPage(p).contains(pt) || l == m_liens.constEnd())
        return nullptr;
    const QPointF q = versPoints(p, pt);
    const QPointF f(q.x() / m_infos.tailles[p].width(), q.y() / m_infos.tailles[p].height());
    for (const PdfLien &x : *l)
        if (x.zone.contains(f))
            return &x;
    return nullptr;
}

PdfVue::Repere PdfVue::repereSous(QPoint pt)
{
    if (m_infos.tailles.isEmpty())
        return {};
    const int p = pageSous(pt);
    const QPointF q = versPoints(p, pt);
    const auto mots = m_mots.constFind(p);
    if (mots == m_mots.constEnd() || mots->isEmpty())
        return {};
    // Mot le plus proche, l'écart vertical comptant davantage que l'horizontal.
    int choix = 0;
    double mieux = 1e18;
    for (int i = 0; i < mots->size(); ++i) {
        const QRectF &b = mots->at(i).boite;
        const double dx = std::max({b.left() - q.x(), 0.0, q.x() - b.right()});
        const double dy = std::max({b.top() - q.y(), 0.0, q.y() - b.bottom()});
        const double d = dx * dx + 25 * dy * dy;
        if (d < mieux) {
            mieux = d;
            choix = i;
        }
    }
    const PdfMot &m = mots->at(choix);
    int lettre = 0;
    while (lettre < m.lettres.size() && q.x() > m.lettres[lettre].center().x())
        ++lettre;
    return {p, choix, lettre};
}

void PdfVue::etendreSelection(QPoint p)
{
    const Repere r = repereSous(p);
    if (r.page < 0)
        return;
    if (m_debut.page < 0)
        m_debut = r;
    m_bout = r;
    for (int i = std::min(m_debut.page, r.page); i <= std::max(m_debut.page, r.page); ++i)
        demanderMots(i);
    viewport()->update();
}

QVector<QRectF> PdfVue::zonesSelection(int page) const
{
    QVector<QRectF> z;
    if (m_debut.page < 0 || m_debut == m_bout)
        return z;
    const auto [a, b] = std::minmax(m_debut, m_bout);
    const auto mots = m_mots.constFind(page);
    if (page < a.page || page > b.page || mots == m_mots.constEnd() || mots->isEmpty())
        return z;
    const int i0 = page == a.page ? a.mot : 0;
    const int i1 = page == b.page ? b.mot : int(mots->size()) - 1;
    for (int i = i0; i <= i1 && i < mots->size(); ++i) {
        const PdfMot &m = mots->at(i);
        const int l0 = page == a.page && i == a.mot ? a.lettre : 0;
        const int l1 = page == b.page && i == b.mot ? b.lettre : int(m.lettres.size());
        QRectF r;
        for (int l = l0; l < l1; ++l)
            r |= m.lettres[l];
        if (r.isEmpty())
            continue;
        // Relie les mots d'une même ligne pour un surlignage continu.
        if (!z.isEmpty() && std::abs(z.last().center().y() - r.center().y()) < r.height() / 2 && r.left() >= z.last().right() - 1
            && r.left() - z.last().right() < r.height())
            z.last() |= r;
        else
            z.append(r);
    }
    return z;
}

QString PdfVue::texteSelectionne(int page) const
{
    QString s;
    const auto [a, b] = std::minmax(m_debut, m_bout);
    const auto mots = m_mots.value(page);
    const int i0 = page == a.page ? a.mot : 0;
    const int i1 = std::min(page == b.page ? b.mot : FIN, int(mots.size()) - 1);
    for (int i = i0; i <= i1; ++i) {
        const PdfMot &m = mots[i];
        const int l0 = page == a.page && i == a.mot ? a.lettre : 0;
        const int l1 = page == b.page && i == b.mot ? b.lettre : int(m.texte.size());
        s += m.texte.mid(l0, l1 - l0);
        if (i == i1)
            break;
        const QRectF &x = m.boite, &y = mots[i + 1].boite;
        if (std::abs(x.center().y() - y.center().y()) > std::min(x.height(), y.height()) / 2)
            s += QLatin1Char('\n');
        else if (m.espaceApres)
            s += QLatin1Char(' ');
    }
    if (page < b.page)
        s += QLatin1Char('\n');
    return s;
}

QString PdfVue::texteSelectionne() const
{
    QString s;
    if (aSelection())
        for (int p = std::min(m_debut.page, m_bout.page); p <= std::max(m_debut.page, m_bout.page); ++p)
            s += texteSelectionne(p);
    return s;
}

void PdfVue::toutSelectionner()
{
    if (m_infos.tailles.isEmpty())
        return;
    arreterCopie();
    m_debut = {0, 0, 0};
    m_bout = {m_infos.nbPages() - 1, FIN, FIN};
    viewport()->update();
}

void PdfVue::copier()
{
    if (!aSelection())
        return;
    m_copie = Copie{std::min(m_debut.page, m_bout.page)};
    poursuivreCopie();
}

// Le texte est demandé une page à la fois : entre deux, les pages affichées
// continuent d'être dessinées, et un long document ne remplit pas la mémoire.
void PdfVue::poursuivreCopie()
{
    const int debut = std::min(m_debut.page, m_bout.page), fin = std::max(m_debut.page, m_bout.page);
    for (; m_copie->page <= fin; ++m_copie->page) {
        const int p = m_copie->page;
        if (!m_mots.contains(p)) { // suite à l'arrivée du texte
            m_copie->demandee = true;
            if (fin - debut >= 20)
                emit copieAvance(p - debut, fin - debut + 1);
            return demanderMots(p);
        }
        m_copie->texte += texteSelectionne(p);
        if (std::exchange(m_copie->demandee, false) && !rectPage(p).intersects(viewport()->rect())) {
            m_mots.remove(p);
            m_motsDemandes.remove(p);
        }
    }
    QApplication::clipboard()->setText(m_copie->texte);
    arreterCopie();
}

void PdfVue::arreterCopie()
{
    if (std::exchange(m_copie, {}))
        emit copieAvance(0, 0);
}

void PdfVue::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::MiddleButton)
        m_molette = e->position().toPoint();
    if (e->button() != Qt::LeftButton)
        return QAbstractScrollArea::mousePressEvent(e);
    m_appui = e->position().toPoint();
    m_bouton = true;
    m_glisse = false;
    arreterCopie();
    m_debut = m_bout = {};
    viewport()->update();
}

void PdfVue::mouseMoveEvent(QMouseEvent *e)
{
    const QPoint p = e->position().toPoint();
    if (m_bouton) {
        if (!m_glisse && (p - m_appui).manhattanLength() >= QApplication::startDragDistance()) {
            m_glisse = true;
            m_debut = repereSous(m_appui);
            m_defilement.start();
        }
        if (m_glisse)
            etendreSelection(p);
        return;
    }
    const PdfLien *l = lienSous(p);
    bool surTexte = false;
    if (!l && !m_infos.tailles.isEmpty()) {
        const int page = pageSous(p);
        const QPointF q = versPoints(page, p);
        const auto mots = m_mots.constFind(page);
        if (mots != m_mots.constEnd())
            surTexte = std::any_of(mots->begin(), mots->end(), [&](const PdfMot &m) { return m.boite.contains(q); });
    }
    viewport()->setCursor(l ? Qt::PointingHandCursor : surTexte ? Qt::IBeamCursor : Qt::ArrowCursor);
    survolerLien(l, p);
}

// Dit où mène un lien : un aperçu de l'endroit visé dans ce document, ou l'adresse.
void PdfVue::survolerLien(const PdfLien *l, QPoint p)
{
    if (l && l->genre == PdfLien::Interne && l->dest.page >= 0) {
        QToolTip::hideText();
        const int page = pageSous(p);
        const QSizeF t = m_infos.tailles[page];
        const QRect r = versEcran(page, {l->zone.x() * t.width(), l->zone.y() * t.height(), l->zone.width() * t.width(), l->zone.height() * t.height()}).toAlignedRect();
        m_apercu->montrer(l->dest, tr("Page %1").arg(m_infos.etiquettes.value(l->dest.page)), {viewport()->mapToGlobal(r.topLeft()), r.size()}, m_rotation, m_inverse);
        return;
    }
    m_apercu->cacher();
    if (l && l->genre != PdfLien::Action)
        QToolTip::showText(viewport()->mapToGlobal(p), l->cible.toHtmlEscaped(), viewport());
    else
        QToolTip::hideText();
}

bool PdfVue::viewportEvent(QEvent *e)
{
    switch (e->type()) {
    case QEvent::Leave:
    case QEvent::Hide:
    case QEvent::Wheel:
    case QEvent::MouseButtonPress:
    case QEvent::ContextMenu: m_apercu->cacher(); break;
    default: break;
    }
    return QAbstractScrollArea::viewportEvent(e);
}

void PdfVue::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::MiddleButton) {
        const PdfLien *l = lienSous(e->position().toPoint());
        if (l && l == lienSous(m_molette)) {
            const PdfLien copie = *l;
            emit lienEnFace(copie);
        }
        return;
    }
    if (e->button() != Qt::LeftButton)
        return QAbstractScrollArea::mouseReleaseEvent(e);
    const bool clic = m_bouton && !m_glisse;
    m_bouton = m_glisse = false;
    m_defilement.stop();
    if (clic) {
        if (const PdfLien *l = lienSous(e->position().toPoint())) {
            const PdfLien copie = *l;
            emit lienActive(copie);
        }
    } else if (QApplication::clipboard()->supportsSelection()) {
        const QString t = texteSelectionne();
        if (!t.isEmpty())
            QApplication::clipboard()->setText(t, QClipboard::Selection);
    }
}

void PdfVue::mouseDoubleClickEvent(QMouseEvent *e)
{
    const Repere r = repereSous(e->position().toPoint());
    if (r.page < 0 || lienSous(e->position().toPoint()))
        return;
    const PdfMot &m = m_mots[r.page][r.mot];
    m_debut = {r.page, r.mot, 0};
    m_bout = {r.page, r.mot, int(m.texte.size())};
    viewport()->update();
}

void PdfVue::contextMenuEvent(QContextMenuEvent *e)
{
    if (m_bouton) // une sélection est en cours
        return;
    const PdfLien *l = e->reason() == QContextMenuEvent::Mouse ? lienSous(e->pos()) : nullptr;
    emit menuDemande(e->globalPos(), l ? std::optional(*l) : std::nullopt);
}

void PdfVue::keyPressEvent(QKeyEvent *e)
{
    // Les autres touches sont des raccourcis de la fenêtre (Fenetre::raccourcis).
    const int ligne = verticalScrollBar()->singleStep(), ecran = viewport()->height() * 9 / 10;
    const bool maj = e->modifiers() & Qt::ShiftModifier;
    if (e->matches(QKeySequence::Copy))
        copier();
    else if (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier))
        QAbstractScrollArea::keyPressEvent(e);
    else if (e->key() == Qt::Key_Home)
        bordDocument(true);
    else if (e->key() == Qt::Key_End)
        bordDocument(false);
    else if (e->key() == Qt::Key_Space)
        defiler(0, maj ? -ecran : ecran);
    else if (e->key() == Qt::Key_Backspace || (e->key() == Qt::Key_PageUp && !maj))
        defiler(0, -ecran);
    else if (e->key() == Qt::Key_PageDown && !maj)
        defiler(0, ecran);
    else if (e->key() == Qt::Key_Down)
        defiler(0, ligne);
    else if (e->key() == Qt::Key_Up)
        defiler(0, -ligne);
    else
        QAbstractScrollArea::keyPressEvent(e);
}

// --- Recherche ---

void PdfVue::chercher(const QString &texte)
{
    m_termes = texte.isEmpty() ? QStringList() : QStringList{texte};
    m_passage = false;
    lancerRecherche(position().page);
}

void PdfVue::chercherPassage(const QStringList &termes, int page)
{
    m_termes = termes;
    m_passage = true;
    lancerRecherche(page);
    m_attendPremier = false; // absent de cette page : y rester
    m_aMontrer = true;
    m_ancienPage = page;
}

void PdfVue::lancerRecherche(int depart)
{
    const bool aucune = m_termes.isEmpty();
    ++m_numero;
    m_aMontrer = false;
    m_ancienPage = -1;
    m_ancienIndice = 0;
    m_resultats.clear();
    m_nbResultats = 0;
    m_resPage = m_resIndice = -1;
    m_attendPremier = !aucune;
    if (aucune)
        m_travail->arreterRecherche();
    else
        m_travail->chercher(m_numero, m_termes, depart, m_passage);
    viewport()->update();
    m_finie = aucune;
    emit rechercheChangee(m_finie);
}

int PdfVue::resultatCourant() const
{
    if (m_resPage < 0)
        return 0;
    int n = m_resIndice + 1;
    for (auto i = m_resultats.constBegin(); i != m_resultats.constEnd() && i.key() < m_resPage; ++i)
        n += int(i->size());
    return n;
}

void PdfVue::resultatSuivant(bool avant)
{
    if (m_resPage < 0)
        return;
    auto i = m_resultats.constFind(m_resPage);
    m_resIndice += avant ? 1 : -1;
    if (m_resIndice >= i->size()) {
        if (++i == m_resultats.constEnd())
            i = m_resultats.constBegin();
        m_resIndice = 0;
    } else if (m_resIndice < 0) {
        if (i == m_resultats.constBegin())
            i = m_resultats.constEnd();
        --i;
        m_resIndice = int(i->size()) - 1;
    }
    m_resPage = i.key();
    montrerResultat();
    emit rechercheChangee(m_finie);
}

void PdfVue::montrerResultat()
{
    if (!m_continu && rangeeDe(m_resPage) != m_rangee)
        allerA({m_resPage, 0});
    m_visee = m_resPage;
    const QRect r = versEcran(m_resPage, m_resultats[m_resPage][m_resIndice]).toRect();
    if (r.top() < 20 || r.bottom() > viewport()->height() - 20)
        verticalScrollBar()->setValue(verticalScrollBar()->value() + r.center().y() - viewport()->height() / 3);
    if (r.left() < 0 || r.right() > viewport()->width())
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() + r.center().x() - viewport()->width() / 2);
    surveiller();
}
