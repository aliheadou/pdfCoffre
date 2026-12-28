#include "Apercu.h"
#include "PdfTravail.h"
#include "Teintes.h"
#include <QPainter>
#include <QScreen>
#include <QStyleOption>
#include <QTransform>
#include <algorithm>
#include <cmath>
#include <poppler-qt6.h>

namespace {
constexpr int ATTENTE = 300; // ms, souris arrêtée sur le lien
constexpr int MARGE = 8, ECART = 6; // autour du bloc ; entre le lien et lui
// Pixels logiques par point : la taille habituelle, et la plus petite qui se lise encore.
constexpr double ECHELLE = 1.15, ECHELLE_MIN = 0.85;
constexpr double AU_DESSUS = 14, RESTE_MIN = 72; // points regardés avant la destination, et au moins jusqu'en bas

// Ce qui est écrit dans une image, dont le fond est la couleur de son premier pixel.
class Encre
{
public:
    explicit Encre(const QImage &image) : m_image(image.convertToFormat(QImage::Format_RGB32)), m_fond(m_image.pixel(0, 0)) {}
    bool ligne(int y, int x0, int x1) const
    {
        const auto *l = reinterpret_cast<const QRgb *>(m_image.constScanLine(y));
        return std::any_of(l + x0, l + x1, [this](QRgb p) { return visible(p); });
    }
    bool colonne(int x, int y0, int y1) const
    {
        for (int y = y0; y < y1; ++y)
            if (visible(reinterpret_cast<const QRgb *>(m_image.constScanLine(y))[x]))
                return true;
        return false;
    }

private:
    bool visible(QRgb p) const
    {
        return std::abs(qRed(p) - qRed(m_fond)) + std::abs(qGreen(p) - qGreen(m_fond)) + std::abs(qBlue(p) - qBlue(m_fond)) > 60;
    }
    QImage m_image;
    QRgb m_fond;
};

// L'espace blanc entre deux colonnes de texte : près du milieu de la page, sur
// toute la hauteur, avec du texte de part et d'autre. Vide s'il n'y en a pas.
std::pair<int, int> gouttiere(const Encre &e, int largeur, int y0, int y1, int large)
{
    std::pair<int, int> mieux{0, 0};
    for (int x = largeur * 2 / 5, debut = x; x <= largeur * 3 / 5; ++x) {
        if (x < largeur * 3 / 5 && !e.colonne(x, y0, y1))
            continue;
        if (x - debut > mieux.second - mieux.first)
            mieux = {debut, x};
        debut = x + 1;
    }
    return mieux.second - mieux.first >= large ? mieux : std::pair{0, 0};
}

// destination : sa place dans la bande, en pixels ; gauche négatif : inconnue.
// k : pixels par point.
QRect cadrer(const QImage &bande, QPoint destination, const QSize &max, double k)
{
    const Encre e(bande);
    const int l = bande.width(), h = bande.height();
    const int gauche = destination.x();
    const auto suivante = [&](int y, bool ecrite) { // première rangée, à partir de y, écrite ou blanche
        while (y < h && e.ligne(y, 0, l) != ecrite)
            ++y;
        return y;
    };
    int y0 = suivante(0, true);
    if (y0 == h)
        return {};
    // Sans la ligne de texte qui finit au-dessus de la destination.
    for (int fin = suivante(y0, false); fin <= destination.y(); fin = suivante(y0, false)) {
        const int y = suivante(fin, true);
        if (y == h)
            break;
        y0 = y;
    }
    // Le bas : entre deux lignes, si possible.
    int y1 = std::min(h, y0 + max.height());
    if (y1 < h || e.ligne(h - 1, 0, l))
        for (int y = y1 - 1; y > y0 + max.height() / 2; --y)
            if (!e.ligne(y, 0, l)) {
                y1 = y;
                break;
            }
    while (y1 > y0 + 1 && !e.ligne(y1 - 1, 0, l))
        --y1;

    int x0 = 0, x1 = l;
    if (const auto [a, b] = gouttiere(e, l, y0, y1, qRound(7 * k)); gauche >= 0 && b > a)
        (gauche < (a + b) / 2 ? x1 : x0) = (a + b) / 2;
    while (x0 < x1 - 1 && !e.colonne(x0, y0, y1))
        ++x0;
    while (x1 > x0 + 1 && !e.colonne(x1 - 1, y0, y1))
        --x1;
    return {QPoint(x0, y0), QPoint(x1 - 1, y1 - 1)};
}
} // namespace

QImage dessinerApercu(Poppler::Document &doc, const DemandeApercu &d)
{
    const auto page = doc.page(d.dest.page);
    const QSizeF t = page ? page->pageSizeF() : QSizeF();
    if (t.width() < 1 || t.height() < 1)
        return {};
    const double haut = d.dest.haut < 0 ? 0 : std::clamp(d.dest.haut * t.height() - AU_DESSUS, 0.0, std::max(0.0, t.height() - RESTE_MIN));
    const QSize max = DemandeApercu::MAX * d.finesse;
    const auto dessiner = [&](double k, const QRectF &z) { // z : en points
        return page->renderToImage(72 * k, 72 * k, qRound(z.x() * k), qRound(z.y() * k), std::max(1, qRound(z.width() * k)), std::max(1, qRound(z.height() * k)));
    };

    double k = ECHELLE * d.finesse;
    // Assez haute pour passer l'espace blanc qui précède un titre de chapitre.
    const QRectF bande(0, haut, t.width(), std::min(t.height() - haut, 3 * DemandeApercu::MAX.height() / ECHELLE));
    QImage image = dessiner(k, bande);
    if (image.isNull())
        return {};
    const QPoint destination(d.dest.gauche < 0 ? -1 : qRound(d.dest.gauche * t.width() * k), d.dest.haut < 0 ? 0 : qRound((d.dest.haut * t.height() - haut) * k));
    QRect r = cadrer(image, destination, max, k);
    if (r.isEmpty())
        return {};
    if (r.width() > max.width()) { // trop large : plus petit, puis coupé à droite
        const double k2 = std::max(ECHELLE_MIN * d.finesse, k * max.width() / r.width());
        const QRectF z(r.x() / k, bande.y() + r.y() / k, r.width() / k, std::min(t.height() - bande.y() - r.y() / k, max.height() / k2));
        image = dessiner(k2, z);
        r = image.isNull() ? QRect() : cadrer(image, {-1, 0}, max, k2);
        if (r.isEmpty())
            return {};
        r.setWidth(std::min(r.width(), max.width()));
    }
    image = image.copy(r);
    if (d.inverse)
        inverserClarte(image);
    if (d.rotation)
        image = image.transformed(QTransform().rotate(90 * d.rotation));
    image.setDevicePixelRatio(d.finesse);
    return image;
}

// Ne prend ni la souris ni le clavier : la page garde les deux.
Apercu::Apercu(PdfTravail *travail, QWidget *parent) : QWidget(parent, Qt::ToolTip), m_travail(travail)
{
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    m_attente.setSingleShot(true);
    m_attente.setInterval(ATTENTE);
    connect(&m_attente, &QTimer::timeout, this, [this] { m_travail->demanderApercu(m_demande); });
    connect(travail, &PdfTravail::apercuPret, this, [this](int numero, const QImage &image) {
        if (numero != m_demande.numero || m_lien.isNull())
            return;
        m_image = image;
        const QSizeF i = image.deviceIndependentSize();
        const int l = std::max(qCeil(i.width()), fontMetrics().horizontalAdvance(m_titre));
        resize(l + 2 * MARGE, qCeil(i.height()) + (image.isNull() ? 0 : MARGE) + fontMetrics().height() + 2 * MARGE);
        const QScreen *ecran = parentWidget()->screen();
        move(place(m_lien, size(), ecran->availableGeometry()));
        show();
        update();
    });
}

void Apercu::montrer(const PdfDest &dest, const QString &titre, const QRect &lien, int rotation, bool inverse)
{
    if (lien == m_lien)
        return;
    cacher();
    m_lien = lien;
    m_titre = titre;
    m_demande = {m_demande.numero, dest, parentWidget()->devicePixelRatioF(), rotation, inverse};
    m_attente.start();
}

void Apercu::cacher()
{
    ++m_demande.numero;
    m_attente.stop();
    m_lien = {};
    hide();
}

QPoint Apercu::place(const QRect &lien, const QSize &t, const QRect &ecran)
{
    const int dessous = lien.bottom() + 1 + ECART, dessus = lien.top() - ECART - t.height();
    const bool tient = dessous + t.height() <= ecran.bottom() + 1 || dessus < ecran.top();
    return {std::clamp(lien.center().x() - t.width() / 2, ecran.left(), std::max(ecran.left(), ecran.right() + 1 - t.width())), tient ? dessous : dessus};
}

void Apercu::paintEvent(QPaintEvent *)
{
    QPainter g(this);
    QStyleOptionFrame o;
    o.initFrom(this);
    style()->drawPrimitive(QStyle::PE_PanelTipLabel, &o, &g, this);
    const QSizeF i = m_image.deviceIndependentSize();
    if (!m_image.isNull()) {
        const QRectF papier(1, 1, width() - 2, i.height() + 2 * MARGE - 1);
        g.fillRect(papier, m_demande.inverse ? Qt::black : Qt::white);
        g.drawImage(QPointF(MARGE, MARGE), m_image);
    }
    g.setPen(palette().color(QPalette::PlaceholderText));
    g.drawText(QRect(MARGE, height() - fontMetrics().height() - MARGE * 3 / 4, width() - 2 * MARGE, fontMetrics().height()), Qt::AlignLeft | Qt::AlignVCenter, m_titre);
}
