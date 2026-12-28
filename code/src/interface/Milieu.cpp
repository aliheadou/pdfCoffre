#include "Milieu.h"
#include "Theme.h"
#include <QChildEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSplitter>
#include <cstdlib>
#include <utility>

namespace {
// En pointillés ; plein, dans la couleur d'accent, quand la barre y est.
class Repere : public QWidget
{
public:
    static constexpr int LARGEUR = 9;
    explicit Repere(QWidget *fenetre) : QWidget(fenetre) { setAttribute(Qt::WA_TransparentForMouseEvents); }
    void definirAtteint(bool oui)
    {
        if (std::exchange(m_atteint, oui) != oui)
            update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter g(this);
        const Couleurs &c = Theme::couleurs();
        if (m_atteint)
            return g.fillRect(QRect(LARGEUR / 2 - 1, 0, 3, height()), c.accent);
        g.setPen(QPen(c.accent, 1, Qt::DashLine));
        g.drawLine(LARGEUR / 2, 0, LARGEUR / 2, height());
    }

private:
    bool m_atteint = false;
};
} // namespace

Milieu::Milieu(QSplitter *barre, std::function<int()> place) : QObject(barre), m_barre(barre), m_place(std::move(place))
{
    barre->installEventFilter(this); // la prise de la barre n'existe qu'avec la seconde moitié
    connect(barre, &QSplitter::splitterMoved, this, &Milieu::suivre);
}

bool Milieu::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_barre) {
        if (e->type() == QEvent::ChildPolished)
            if (auto *prise = qobject_cast<QSplitterHandle *>(static_cast<QChildEvent *>(e)->child()))
                prise->installEventFilter(this);
        return false;
    }
    switch (e->type()) {
    case QEvent::MouseButtonPress: m_tiree = static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton; break;
    case QEvent::MouseButtonRelease:
    case QEvent::Hide: cacher(); break;
    case QEvent::MouseButtonDblClick:
        cacher();
        if (static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton && deplacer(m_place()))
            emit m_barre->splitterMoved(m_place(), 1);
        return true;
    default: break;
    }
    return false;
}

bool Milieu::deplacer(int place)
{
    const auto t = m_barre->sizes();
    if (t.size() != 2)
        return false;
    if (t[0] != place)
        m_barre->setSizes({place, t[0] + t[1] - place});
    return m_barre->sizes().constFirst() == place;
}

void Milieu::suivre()
{
    if (!m_tiree || m_barre->count() != 2)
        return;
    const int place = m_place();
    const bool atteint = std::abs(m_barre->sizes().constFirst() - place) <= PORTEE && deplacer(place);
    if (!m_repere)
        m_repere = new Repere(m_barre->window()); // pas dans la barre : elle en ferait une troisième moitié
    const QPoint p = m_barre->mapTo(m_barre->window(), QPoint(place + m_barre->handleWidth() / 2 - Repere::LARGEUR / 2, 0));
    m_repere->setGeometry(p.x(), p.y(), Repere::LARGEUR, m_barre->height());
    static_cast<Repere *>(m_repere)->definirAtteint(atteint);
    m_repere->show();
    m_repere->raise();
}

void Milieu::cacher()
{
    m_tiree = false;
    if (m_repere)
        m_repere->hide();
}
