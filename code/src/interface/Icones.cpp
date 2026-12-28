#include "Icones.h"
#include "Theme.h"
#include <QHash>
#include <QIconEngine>
#include <QPainter>
#include <QPixmap>
#include <QPixmapCache>
#include <QSvgRenderer>
#include <QToolButton>

namespace {
QByteArray dessin(const QString &nom)
{
    static const QHash<QString, QByteArray> traits{
        {"precedent", "<path d='M19 12H5M11 6l-6 6 6 6'/>"},
        {"suivant", "<path d='M5 12h14M13 6l6 6-6 6'/>"},
        {"pdfPrecedent", "<path d='M11 7V4h6l3.5 3.5V20H11v-3M14 12H3M6.5 8.5L3 12l3.5 3.5'/>"},
        {"pdfSuivant", "<path d='M13 7V4H7L3.5 7.5V20H13v-3M10 12h11M17.5 8.5L21 12l-3.5 3.5'/>"},
        {"sommaire", "<path d='M9 6h11M9 12h11M9 18h11M4 6h.5M4 12h.5M4 18h.5'/>"},
        {"moins", "<circle cx='11' cy='11' r='6.5'/><path d='M16 16l4 4M8.5 11h5'/>"},
        {"plus", "<circle cx='11' cy='11' r='6.5'/><path d='M16 16l4 4M8.5 11h5M11 8.5v5'/>"},
        {"chercher", "<circle cx='11' cy='11' r='6.5'/><path d='M16 16l4 4'/>"},
        {"ouvrir", "<path d='M4 19V6h5l2 2h8v3M4 19l3-8h14l-3 8z'/>"},
        {"accueil", "<path d='M4 11.5L12 4.5l8 7M6.5 9.8V19.5h11V9.8M10.2 19.5v-5h3.6v5'/>"},
        {"panneau", "<rect x='3.5' y='5' width='17' height='14' rx='2'/><path d='M9.5 5v14'/>"},
        {"trier", "<path d='M7 5v14M4 16l3 3 3-3M13 7h7M13 12h5M13 17h3'/>"},
        {"replier", "<path d='M7 4l5 5 5-5M7 20l5-5 5 5'/>"},
        {"actualiser", "<path d='M19 12a7 7 0 1 1-2.2-5.1M19 4v4.5h-4.5'/>"},
        {"coffres", "<path d='M8 9l4-4 4 4M8 15l4 4 4-4'/>"},
        {"apparence", "<circle cx='12' cy='12' r='7.5'/><path d='M12 4.5v15M14.5 5v14M17 6.5v11'/>"},
        {"inverser", "<path d='M7 3.5h7l4 4V20.5H7zM7 20.5L18 9'/>"},
        {"double", "<rect x='3.5' y='4.5' width='17' height='15' rx='2'/><path d='M12 4.5v15'/>"},
        {"aCote", "<rect x='3.5' y='5' width='7' height='14' rx='1.2'/><rect x='13.5' y='5' width='7' height='14' rx='1.2'/>"},
        {"document", "<path d='M7 3.5h7l4 4V20.5H7zM14 3.5V8h4M10 12h5M10 15.5h5'/>"},
        {"haut", "<path d='M6 15l6-6 6 6'/>"},
        {"bas", "<path d='M6 9l6 6 6-6'/>"},
        {"plie", "<path d='M10 7l5 5-5 5'/>"},
        {"deplie", "<path d='M7 10l5 5 5-5'/>"},
        {"modifier", "<path d='M5 19l.9-3.8L16 5.1a1.6 1.6 0 0 1 2.3 0l.6.6a1.6 1.6 0 0 1 0 2.3L8.8 18.1zM14 7.2l2.8 2.8'/>"},
        {"info", "<path d='M12 4.5a7.5 7.5 0 1 0 0 15 7.5 7.5 0 0 0 0-15zM12 11v5M12 8h.01'/>"},
        {"fermer", "<path d='M6 6l12 12M18 6L6 18'/>"},
    };
    return traits.value(nom);
}

QByteArray svg(const QByteArray &dessin, const QByteArray &couleur)
{
    return "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'><g fill='none' stroke='" + couleur
           + "' stroke-width='1.7' stroke-linecap='round' stroke-linejoin='round'>" + dessin + "</g></svg>";
}

class Trait : public QIconEngine
{
public:
    Trait(QByteArray dessin, bool forte) : m_dessin(std::move(dessin)), m_forte(forte) {}
    QIconEngine *clone() const override { return new Trait(m_dessin, m_forte); }
    void paint(QPainter *g, const QRect &r, QIcon::Mode mode, QIcon::State etat) override
    {
        const Couleurs &t = Theme::couleurs();
        const QByteArray c = (m_forte || etat == QIcon::On ? t.encre : t.doux).name().toLatin1();
        const double dpr = g->device()->devicePixelRatioF();
        const QString cle = QStringLiteral("trait/%1/%2/%3x%4").arg(QString::fromLatin1(c + m_dessin)).arg(dpr).arg(r.width()).arg(r.height());
        QPixmap p;
        if (!QPixmapCache::find(cle, &p)) {
            p = QPixmap(r.size() * dpr);
            p.fill(Qt::transparent);
            QPainter q(&p);
            QSvgRenderer rendu(svg(m_dessin, c));
            rendu.setAspectRatioMode(Qt::KeepAspectRatio);
            rendu.render(&q);
            q.end();
            p.setDevicePixelRatio(dpr);
            QPixmapCache::insert(cle, p);
        }
        g->save();
        if (mode == QIcon::Disabled)
            g->setOpacity(g->opacity() * 0.35);
        g->drawPixmap(r.topLeft(), p);
        g->restore();
    }
    QPixmap pixmap(const QSize &taille, QIcon::Mode mode, QIcon::State etat) override
    {
        QPixmap p(taille);
        p.fill(Qt::transparent);
        QPainter g(&p);
        paint(&g, QRect(QPoint(), taille), mode, etat);
        return p;
    }

private:
    QByteArray m_dessin;
    bool m_forte;
};
} // namespace

QIcon icone(const QString &nom, bool forte) { return QIcon(new Trait(dessin(nom), forte)); }

void dessinerIcone(QPainter *g, const QRectF &place, const QString &nom, const QColor &couleur)
{
    QSvgRenderer(svg(dessin(nom), couleur.name().toLatin1())).render(g, place);
}

QToolButton *boutonOutil(const QString &nom, const QString &aide, QWidget *parent)
{
    auto *b = new QToolButton(parent);
    b->setIcon(icone(nom));
    b->setIconSize({18, 18});
    b->setFixedSize(30, 30);
    b->setAutoRaise(true);
    b->setToolTip(aide);
    b->setFocusPolicy(Qt::NoFocus);
    return b;
}
