#include "Onglets.h"
#include "Bande.h"
#include "Icones.h"
#include "Onglet.h"
#include "Style.h"
#include "Theme.h"
#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QStyleOptionTab>
#include <QTabBar>
#include <algorithm>
#include <utility>

// Où un onglet tiré se poserait : un trait entre deux onglets, ou toute une zone.
class Repere : public QWidget
{
public:
    explicit Repere(QWidget *parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }
    void montrer(const QRect &ici, bool zone)
    {
        m_zone = zone;
        setGeometry(ici);
        show();
        raise();
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter g(this);
        QColor c = Theme::couleurs().accent;
        if (!m_zone)
            return g.fillRect(rect(), c);
        g.setPen(QPen(c, 2));
        c.setAlpha(28);
        g.setBrush(c);
        g.drawRect(rect().adjusted(1, 1, -1, -1));
    }

private:
    bool m_zone = false;
};

namespace {
// L'onglet tiré, juste sous la souris : la barre et le repère restent visibles.
class Fantome : public QWidget
{
public:
    Fantome(const QPixmap &image, QWidget *parent) : QWidget(parent), m_image(image)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        resize(image.deviceIndependentSize().toSize());
    }
    static constexpr int DESSOUS = 14;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter g(this);
        g.drawPixmap(0, 0, m_image);
        g.setPen(Theme::couleurs().rail);
        g.drawPolyline(QPolygon({{0, 14}, {0, height() - 1}, {width() - 1, height() - 1}, {width() - 1, 14}})); // le haut porte le trait orange
    }

private:
    QPixmap m_image;
};

// QTabBar change déjà l'ordre de ses onglets à la souris. Au-dessus du voisin,
// ou des pages s'il n'y en a pas, la barre prend le relais ; elle est alors
// telle qu'avant le geste.
class Barre : public QTabBar
{
public:
    explicit Barre(Onglets *hote) : QTabBar(hote), m_hote(hote) { setMouseTracking(true); }

    // Plus rien n'est tiré, quoi qu'il arrive au bouton de la souris.
    void renoncer()
    {
        if (m_etat == Dehors)
            effacer();
        if (m_etat != Repos)
            m_etat = Abandon;
    }

protected:
    void initStyleOption(QStyleOptionTab *o, int i) const override
    {
        QTabBar::initStyleOption(o, i);
        if (const QString t = tabText(i); t.contains(Style::separation()))
            o->text = t; // entier : Style n'abrège que le nom
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        QTabBar::mousePressEvent(e);
        const QPoint p = e->position().toPoint();
        if (const int i = tabAt(p); e->button() == Qt::LeftButton && i >= 0) {
            m_etat = Ici;
            m_tire = m_hote->widget(i);
            m_rang = i;
            m_prise = p - tabRect(i).topLeft();
            m_depart = e->globalPosition().toPoint();
        }
    }
    // Tiré aussitôt après un clic : ce n'est pas un double-clic.
    void mouseDoubleClickEvent(QMouseEvent *e) override { mousePressEvent(e); }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        const Etat avant = e->button() == Qt::LeftButton ? std::exchange(m_etat, Repos) : Repos;
        qApp->removeEventFilter(this);
        QTabBar::mouseReleaseEvent(e);
        if (avant == Dehors) {
            effacer();
            const QPoint ecran = e->globalPosition().toPoint();
            if (m_tire && m_hote->voisin())
                emit m_hote->depose(m_tire, m_hote->voisin()->rangSous(ecran));
            else if (m_tire)
                emit m_hote->coupe(m_tire, m_hote->moitieSous(ecran));
        }
    }
    void hideEvent(QHideEvent *e) override
    {
        renoncer();
        QTabBar::hideEvent(e);
    }
    // Échap annule le geste.
    bool eventFilter(QObject *o, QEvent *e) override
    {
        if (e->type() != QEvent::ShortcutOverride && e->type() != QEvent::KeyPress)
            return QTabBar::eventFilter(o, e);
        if (static_cast<QKeyEvent *>(e)->key() != Qt::Key_Escape || !(QGuiApplication::mouseButtons() & Qt::LeftButton))
            return false;
        renoncer();
        e->accept();
        return true;
    }
    QSize tabSizeHint(int) const override { return {200, Style::HAUT_ONGLETS}; } // agrandie ou réduite pour remplir la barre
    QSize minimumTabSizeHint(int) const override { return {130, Style::HAUT_ONGLETS}; } // ensuite, des flèches pour défiler
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (m_etat != Repos && (!(e->buttons() & Qt::LeftButton) || !m_tire)) { // relâché ailleurs, ou fermé entre-temps
            renoncer();
            if (!(e->buttons() & Qt::LeftButton))
                m_etat = Repos;
        }
        if (m_etat == Abandon)
            return;
        if (m_etat != Repos) {
            const QPoint ecran = e->globalPosition().toPoint();
            Onglets *la = cible(ecran);
            if (la && m_etat == Ici)
                partir();
            else if (!la && m_etat == Dehors)
                revenir();
            if (m_etat == Dehors) {
                la->montrerRepere(ecran);
                m_fantome->move(m_fantome->parentWidget()->mapFromGlobal(ecran) + QPoint(-m_appui, Fantome::DESSOUS));
                m_fantome->show();
                m_fantome->raise();
                return;
            }
        }
        QTabBar::mouseMoveEvent(e);
        update(); // la croix suit l'onglet survolé
    }
    void leaveEvent(QEvent *e) override
    {
        QTabBar::leaveEvent(e);
        update();
    }

private:
    enum Etat { Repos, Ici, Dehors, Abandon }; // Dehors : au-dessus de sa cible ; Abandon : jusqu'à ce que le bouton soit relâché

    // Sur quoi il serait déposé ; nullptr : il reste dans sa barre.
    Onglets *cible(const QPoint &ecran) const
    {
        constexpr int JEU = 20; // la main descend un peu quand on change l'ordre des onglets
        Onglets *la = m_hote->voisin() ? m_hote->voisin() : m_hote;
        if (!la->rect().contains(la->mapFromGlobal(ecran)) || (ecran - m_depart).manhattanLength() < QApplication::startDragDistance())
            return nullptr;
        const bool dessous = mapFromGlobal(ecran).y() >= height() + (m_etat == Dehors ? 0 : JEU);
        return la != m_hote || dessous ? la : nullptr;
    }
    void partir()
    {
        // Termine le geste de QTabBar, sans l'animation, et remet l'onglet à sa place.
        const int i = m_hote->indexOf(m_tire);
        const QPoint p = tabRect(i).center();
        QMouseEvent fin(QEvent::MouseButtonRelease, p, mapToGlobal(p), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        setProperty(Style::SANS_ANIMATION, true);
        QTabBar::mouseReleaseEvent(&fin);
        setProperty(Style::SANS_ANIMATION, false);
        moveTab(i, m_rang);
        m_etat = Dehors;
        m_fantome = new Fantome(image(m_hote->indexOf(m_tire)), window());
        qApp->installEventFilter(this);
    }
    void revenir()
    {
        effacer();
        qApp->removeEventFilter(this);
        m_etat = Ici;
        const QPoint p = tabRect(m_hote->indexOf(m_tire)).topLeft() + m_prise;
        QMouseEvent debut(QEvent::MouseButtonPress, p, mapToGlobal(p), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QTabBar::mousePressEvent(&debut);
    }
    void effacer()
    {
        delete m_fantome;
        (m_hote->voisin() ? m_hote->voisin() : m_hote)->cacherRepere();
    }
    QPixmap image(int i)
    {
        const QRect r = tabRect(i);
        const int l = std::min(r.width(), 240);
        m_appui = m_prise.x() * l / std::max(1, r.width());
        QStyleOptionTab o;
        initStyleOption(&o, i);
        o.rect = {0, 0, l, r.height()};
        QPixmap p(o.rect.size() * devicePixelRatioF());
        p.setDevicePixelRatio(devicePixelRatioF());
        p.fill(Qt::transparent);
        QPainter g(&p);
        style()->drawControl(QStyle::CE_TabBarTab, &o, &g, this);
        return p;
    }

    Onglets *m_hote;
    Etat m_etat = Repos;
    QPointer<QWidget> m_tire;
    int m_rang = 0;          // avant le geste
    QPoint m_depart, m_prise; // à l'écran, et dans l'onglet
    int m_appui = 0;          // de même, dans son image
    QPointer<Fantome> m_fantome;
};
} // namespace

Onglets::Onglets(QWidget *parent) : QTabWidget(parent)
{
    setTabBar(new Barre(this));
    setDocumentMode(true);
    tabBar()->setExpanding(true); // après setDocumentMode(), qui l'enlève
    tabBar()->setDrawBase(false);
    tabBar()->setFocusPolicy(Qt::NoFocus); // les touches vont au PDF
    setTabsClosable(true);
    setMovable(true);
    setElideMode(Qt::ElideRight);
    setUsesScrollButtons(true);
    m_trait = new Bande(&Couleurs::accent, this);
    m_trait->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_trait->hide();
    m_repere = new Repere(this);
}

// --- D'un côté à l'autre ---

void Onglets::definirVoisin(Onglets *v)
{
    if (v != m_voisin)
        static_cast<Barre *>(tabBar())->renoncer();
    m_voisin = v;
}

bool Onglets::surLaBarre(const QPoint &ecran) const
{
    return count() > 0 && !tabBar()->isHidden() && mapFromGlobal(ecran).y() < tabBar()->geometry().bottom();
}

int Onglets::rangSous(const QPoint &ecran) const
{
    if (surLaBarre(ecran))
        for (int i = 0; i < count(); ++i)
            if (tabBar()->mapFromGlobal(ecran).x() < tabBar()->tabRect(i).center().x())
                return i;
    return count();
}

int Onglets::moitieSous(const QPoint &ecran) const { return mapFromGlobal(ecran).x() >= width() / 2; }

void Onglets::montrerRepere(const QPoint &ecran)
{
    if (!surLaBarre(ecran)) {
        const int haut = count() > 0 && !tabBar()->isHidden() ? tabBar()->geometry().bottom() + 1 : 0;
        QRect zone = rect().adjusted(0, haut, 0, 0);
        if (!m_voisin)
            moitieSous(ecran) ? zone.setLeft(width() / 2) : zone.setRight(width() / 2 - 1);
        return m_repere->montrer(zone, true);
    }
    constexpr int LARGE = 4, VIDE = 8;
    const int i = rangSous(ecran);
    const QRect r = tabBar()->tabRect(std::min(i, count() - 1));
    const int x = tabBar()->mapTo(this, i < count() ? r.topLeft() : r.topRight() + QPoint(1, 0)).x();
    m_repere->montrer({std::clamp(x - LARGE / 2, 0, std::max(0, width() - LARGE)), VIDE, LARGE, tabBar()->height() - VIDE}, false);
}

void Onglets::cacherRepere() { m_repere->hide(); }

void Onglets::montrerActif(bool actif, bool enHaut)
{
    if (tabBar()->property(Style::EN_RETRAIT).toBool() == actif) {
        tabBar()->setProperty(Style::EN_RETRAIT, !actif);
        tabBar()->update();
    }
    m_trait->setVisible(actif && enHaut);
    m_trait->raise();
}

void Onglets::resizeEvent(QResizeEvent *e)
{
    QTabWidget::resizeEvent(e);
    m_trait->setGeometry(0, 0, width(), Onglet::HAUT_TRAIT);
}

void Onglets::paintEvent(QPaintEvent *)
{
    QPainter g(this);
    const Couleurs &c = Theme::couleurs();
    g.fillRect(rect(), c.fond); // visible tant qu'aucun fichier n'est ouvert
    if (!tabBar()->isHidden())
        g.fillRect(0, 0, width(), Style::HAUT_ONGLETS, c.barre);
    if (count() > 0 || m_invite.isEmpty())
        return;
    constexpr int ICONE = 40, MARGE = 24;
    const int milieu = height() / 2;
    dessinerIcone(&g, QRectF((width() - ICONE) / 2.0, milieu - ICONE - 8, ICONE, ICONE), QStringLiteral("ouvrir"), c.doux);
    g.setPen(c.doux);
    g.drawText(QRect(MARGE, milieu + 8, width() - 2 * MARGE, height() / 2 - 8), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, m_invite);
}
