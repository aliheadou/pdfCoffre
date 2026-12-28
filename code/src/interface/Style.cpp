#include "Style.h"
#include "Icones.h"
#include "Theme.h"
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QDialog>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOption>
#include <QTabBar>
#include <algorithm>

namespace {
constexpr int COUVERTURE_L = 14, COUVERTURE_H = 20, ECART = 9; // dans un onglet
constexpr int BORD = 12, PLACE_CROIX = 34, HAUT_VIDE = 6;

const Couleurs &teintes() { return Theme::couleurs(); }

// Ce qui se trouve derrière une barre de défilement.
QColor fondDerriere(const QWidget *w)
{
    for (; w; w = w->parentWidget())
        if (const auto *a = qobject_cast<const QAbstractScrollArea *>(w)) {
            const QVariant v = a->property(Style::FOND);
            return v.isValid() ? v.value<QColor>() : a->viewport()->palette().color(a->viewport()->backgroundRole());
        }
    return teintes().cote;
}

// Les onglets d'une boîte de dialogue, celle de l'impression par exemple : plus
// petits que ceux des fichiers ouverts, sans couverture ni croix.
bool ongletsDeDialogue(const QWidget *w) { return w && qobject_cast<const QDialog *>(w->window()); }

// Champ d'un autre élément, qui en dessine déjà le cadre.
bool champInterne(const QWidget *w)
{
    const QWidget *p = w ? w->parentWidget() : nullptr;
    return qobject_cast<const QAbstractSpinBox *>(p) || qobject_cast<const QComboBox *>(p);
}
} // namespace

Style::Style() : QProxyStyle(QStringLiteral("Fusion")) {}

QColor Style::melange(const QColor &a, const QColor &b, double t)
{
    return QColor(qRound(a.red() + (b.red() - a.red()) * t), qRound(a.green() + (b.green() - a.green()) * t), qRound(a.blue() + (b.blue() - a.blue()) * t));
}

void Style::arrondi(QPainter *g, const QRectF &r, double rayon, const QColor &fond, const QColor &bord, double e)
{
    g->save();
    g->setRenderHint(QPainter::Antialiasing);
    g->setBrush(fond.isValid() ? QBrush(fond) : QBrush(Qt::NoBrush));
    g->setPen(bord.isValid() ? QPen(bord, e) : QPen(Qt::NoPen));
    const double m = bord.isValid() ? e / 2 : 0;
    g->drawRoundedRect(r.adjusted(m, m, -m, -m), rayon, rayon);
    g->restore();
}

void Style::chevron(QPainter *g, const QRectF &r, Qt::ArrowType sens, const QColor &couleur)
{
    constexpr double L = 3, H = 1.5; // demi-largeur et demi-hauteur
    QPolygonF p;
    switch (sens) {
    case Qt::RightArrow: p << QPointF(-H, -L) << QPointF(H, 0) << QPointF(-H, L); break;
    case Qt::LeftArrow: p << QPointF(H, -L) << QPointF(-H, 0) << QPointF(H, L); break;
    case Qt::UpArrow: p << QPointF(-L, H) << QPointF(0, -H) << QPointF(L, H); break;
    default: p << QPointF(-L, -H) << QPointF(0, H) << QPointF(L, -H);
    }
    g->save();
    g->setRenderHint(QPainter::Antialiasing);
    g->setPen(QPen(couleur, 1.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    g->drawPolyline(p.translated(r.center()));
    g->restore();
}

int Style::pixelMetric(PixelMetric m, const QStyleOption *o, const QWidget *w) const
{
    if (ongletsDeDialogue(w) && m >= PM_TabBarTabOverlap && m <= PM_TabBarScrollButtonWidth)
        return QProxyStyle::pixelMetric(m, o, w);
    switch (m) {
    case PM_SplitterWidth: return 1; // Qt garde une zone de prise plus large
    case PM_ScrollBarExtent: return 10;
    case PM_ScrollBarSliderMin: return 36;
    case PM_ScrollView_ScrollBarSpacing:
    case PM_TabBarBaseHeight:
    case PM_TabBarBaseOverlap:
    case PM_TabBarTabOverlap:
    case PM_TabBarTabShiftVertical:
    case PM_TabBarTabShiftHorizontal:
    case PM_ButtonShiftHorizontal:
    case PM_ButtonShiftVertical: return 0;
    case PM_TabCloseIndicatorWidth:
    case PM_TabCloseIndicatorHeight: return 20;
    case PM_TabBarScrollButtonWidth: return 28;
    case PM_MenuPanelWidth: return 1;
    case PM_MenuHMargin:
    case PM_MenuVMargin: return 5;
    case PM_ToolTipLabelFrameWidth: return 6;
    default: return QProxyStyle::pixelMetric(m, o, w);
    }
}

int Style::styleHint(StyleHint h, const QStyleOption *o, const QWidget *w, QStyleHintReturn *r) const
{
    if (h == SH_EtchDisabledText)
        return 0;
    if (h == SH_MenuBar_AltKeyNavigation) // Alt montre ou cache la barre, voir Fenetre
        return 0;
    if (h == SH_Widget_Animation_Duration && w && w->property(SANS_ANIMATION).toBool())
        return 0;
    if (h == SH_TabBar_CloseButtonPosition)
        return QTabBar::RightSide;
    return QProxyStyle::styleHint(h, o, w, r);
}

QSize Style::sizeFromContents(ContentsType t, const QStyleOption *o, const QSize &s, const QWidget *w) const
{
    QSize r = QProxyStyle::sizeFromContents(t, o, s, w);
    switch (t) {
    case CT_MenuItem:
        if (const auto *m = qstyleoption_cast<const QStyleOptionMenuItem *>(o); m && m->menuItemType != QStyleOptionMenuItem::Separator)
            r += QSize(10, 6);
        break;
    case CT_MenuBarItem: r.setHeight(std::max(r.height(), 28)); break;
    case CT_PushButton: r = {r.width() + 12, std::max(r.height(), 32)}; break;
    case CT_LineEdit: r.setHeight(std::max(r.height(), 30)); break;
    case CT_ItemViewItem: r.setHeight(std::max(r.height() + 4, 26)); break;
    default: break;
    }
    return r;
}

QRect Style::subElementRect(SubElement e, const QStyleOption *o, const QWidget *w) const
{
    if (((e == SE_TabWidgetTabBar || e == SE_TabBarTabText) && ongletsDeDialogue(w)) || (e == SE_LineEditContents && champInterne(w)))
        return QProxyStyle::subElementRect(e, o, w);
    switch (e) {
    case SE_LineEditContents: return o->rect.adjusted(6, 0, -6, 0);
    case SE_TabBarTabRightButton: {
        const int c = pixelMetric(PM_TabCloseIndicatorWidth, o, w);
        return {o->rect.right() + 1 - BORD + 3 - c, o->rect.top() + HAUT_VIDE + (o->rect.height() - HAUT_VIDE - c) / 2, c, c};
    }
    case SE_TabWidgetTabBar: return QProxyStyle::subElementRect(e, o, w).adjusted(6, 0, -6, 0);
    case SE_TabBarTabText: return o->rect.adjusted(BORD + COUVERTURE_L + ECART, 0, -PLACE_CROIX, 0);
    default: return QProxyStyle::subElementRect(e, o, w);
    }
}

QRect Style::subControlRect(ComplexControl c, const QStyleOptionComplex *o, SubControl s, const QWidget *w) const
{
    const auto *b = c == CC_ScrollBar ? qstyleoption_cast<const QStyleOptionSlider *>(o) : nullptr;
    if (!b)
        return QProxyStyle::subControlRect(c, o, s, w);
    const bool debout = b->orientation == Qt::Vertical;
    const int total = debout ? b->rect.height() : b->rect.width();
    const qint64 course = qint64(b->maximum) - b->minimum;
    int taille = total;
    if (course > 0)
        taille = std::min(total, std::max(int(qint64(b->pageStep) * total / (course + std::max(1, b->pageStep))), pixelMetric(PM_ScrollBarSliderMin, o, w)));
    const int debut = sliderPositionFromValue(b->minimum, b->maximum, b->sliderPosition, total - taille, b->upsideDown);
    const auto zone = [&](int de, int longueur) {
        const QRect r = debout ? QRect(0, de, b->rect.width(), longueur) : QRect(de, 0, longueur, b->rect.height());
        return visualRect(b->direction, b->rect, r.translated(b->rect.topLeft()));
    };
    switch (s) {
    case SC_ScrollBarGroove: return b->rect;
    case SC_ScrollBarSlider: return zone(debut, taille);
    case SC_ScrollBarSubPage: return zone(0, debut);
    case SC_ScrollBarAddPage: return zone(debut + taille, total - debut - taille);
    default: return {}; // pas de flèches
    }
}

QIcon Style::standardIcon(StandardPixmap i, const QStyleOption *o, const QWidget *w) const
{
    return i == SP_LineEditClearButton ? icone(QStringLiteral("fermer")) : QProxyStyle::standardIcon(i, o, w);
}

void Style::drawPrimitive(PrimitiveElement e, const QStyleOption *o, QPainter *g, const QWidget *w) const
{
    const Couleurs &c = teintes();
    const bool actif = o->state & State_Enabled, survol = actif && (o->state & State_MouseOver);
    switch (e) {
    case PE_PanelButtonTool:
        if (o->state & (State_On | State_Sunken))
            arrondi(g, o->rect, 6, c.choix);
        else if (survol)
            arrondi(g, o->rect, 6, c.survol);
        return;
    case PE_PanelButtonCommand: {
        const auto *b = qstyleoption_cast<const QStyleOptionButton *>(o);
        const bool principal = w && w->property(ACCENT).toBool(), clavier = (o->state & State_HasFocus) && (o->state & State_KeyboardFocusChange);
        QColor fond = principal ? c.accent : c.choix;
        if (!actif)
            fond = c.survol;
        else if (o->state & State_Sunken)
            fond = melange(fond, c.fond, 0.35);
        else if (survol)
            fond = melange(fond, principal ? QColor(Qt::white) : c.encre, principal ? 0.2 : 0.1);
        const bool defaut = b && (b->features & QStyleOptionButton::DefaultButton);
        const QColor bord = clavier ? (principal ? c.encre : c.accent) : principal ? fond : defaut ? melange(c.trait, c.accent, 0.7) : c.trait;
        arrondi(g, o->rect, 7, fond, bord, clavier ? 2 : 1);
        return;
    }
    case PE_FrameFocusRect:
        if (const auto *v = qobject_cast<const QAbstractItemView *>(w); v && v->selectionMode() == QAbstractItemView::NoSelection)
            return; // rien à y choisir
        arrondi(g, o->rect, 6, {}, melange(c.fond, c.accent, 0.8));
        return;
    case PE_PanelLineEdit:
        if (champInterne(w)) {
            g->fillRect(o->rect, actif ? c.creux : c.survol);
            return;
        }
        arrondi(g, o->rect, 7, actif ? c.creux : c.survol, (o->state & State_HasFocus) ? melange(c.creux, c.accent, 0.6) : QColor());
        return;
    case PE_Frame:
        g->save();
        g->setPen(c.trait);
        g->setBrush(Qt::NoBrush);
        g->drawRect(o->rect.adjusted(0, 0, -1, -1));
        g->restore();
        return;
    case PE_IndicatorCheckBox:
    case PE_IndicatorRadioButton: {
        const bool plein = o->state & (State_On | State_NoChange), rond = e == PE_IndicatorRadioButton;
        const double cote = std::min({o->rect.width(), o->rect.height(), 16});
        QRectF r(0, 0, cote, cote);
        r.moveCenter(QRectF(o->rect).center());
        const QColor bord = plein ? c.accent : melange(c.rail, c.doux, survol || (o->state & State_HasFocus) ? 1 : 0.5);
        g->save();
        if (!actif)
            g->setOpacity(g->opacity() * 0.4);
        arrondi(g, r, rond ? cote / 2 : 4, plein ? c.accent : c.creux, bord);
        if (plein) {
            g->setRenderHint(QPainter::Antialiasing);
            g->setPen(QPen(Qt::black, cote / 9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const auto p = [&](double x, double y) { return r.topLeft() + QPointF(x, y) * cote; };
            if (rond) {
                g->setBrush(Qt::black);
                g->drawEllipse(r.center(), cote / 8, cote / 8);
            } else if (o->state & State_NoChange) {
                g->drawLine(p(0.28, 0.5), p(0.72, 0.5));
            } else {
                g->drawPolyline(QPolygonF{p(0.26, 0.52), p(0.43, 0.69), p(0.75, 0.33)});
            }
        }
        g->restore();
        return;
    }
    case PE_PanelMenu:
        arrondi(g, o->rect, 8, c.cote, c.trait);
        return;
    case PE_PanelTipLabel:
        g->fillRect(o->rect, c.trait);
        g->fillRect(o->rect.adjusted(1, 1, -1, -1), c.choix);
        return;
    case PE_PanelItemViewItem: {
        const auto *i = qstyleoption_cast<const QStyleOptionViewItem *>(o);
        if (i && i->backgroundBrush.style() != Qt::NoBrush)
            g->fillRect(o->rect, i->backgroundBrush);
        if (o->state & State_Selected)
            arrondi(g, o->rect, 6, c.choix);
        else if (survol)
            arrondi(g, o->rect, 6, c.survol);
        return;
    }
    case PE_IndicatorBranch:
        if (o->state & State_Children)
            chevron(g, o->rect, o->state & State_Open ? Qt::DownArrow : Qt::RightArrow, c.doux);
        return;
    case PE_IndicatorArrowUp: return chevron(g, o->rect, Qt::UpArrow, actif ? c.doux : c.rail);
    case PE_IndicatorArrowDown: return chevron(g, o->rect, Qt::DownArrow, actif ? c.doux : c.rail);
    case PE_IndicatorArrowLeft: return chevron(g, o->rect, Qt::LeftArrow, actif ? c.doux : c.rail);
    case PE_IndicatorArrowRight: return chevron(g, o->rect, Qt::RightArrow, actif ? c.doux : c.rail);
    case PE_IndicatorTabClose: { // sur l'onglet actif, et sur celui que la souris survole
        const auto *barre = w ? qobject_cast<const QTabBar *>(w->parentWidget()) : nullptr;
        const bool dessus = barre && barre->underMouse() && barre->tabAt(barre->mapFromGlobal(QCursor::pos())) == barre->tabAt(w->geometry().center());
        if (!(o->state & State_Selected) && !dessus)
            return;
        if (o->state & (State_Raised | State_Sunken))
            arrondi(g, o->rect, 5, o->state & State_Sunken ? c.rail : c.choix);
        icone(QStringLiteral("fermer"), o->state & State_Selected).paint(g, o->rect.adjusted(3, 3, -2, -2));
        return;
    }
    case PE_PanelItemViewRow:
    case PE_FrameTabWidget:
        if (ongletsDeDialogue(w))
            arrondi(g, o->rect, 0, c.fond, c.trait);
        return;
    case PE_FrameTabBarBase:
    case PE_FrameLineEdit:
    case PE_FrameMenu:
    case PE_IndicatorTabTear:
    case PE_IndicatorTabTearRight:
        return;
    case PE_PanelScrollAreaCorner:
        g->fillRect(o->rect, fondDerriere(w));
        return;
    default:
        QProxyStyle::drawPrimitive(e, o, g, w);
    }
}

void Style::drawControl(ControlElement e, const QStyleOption *o, QPainter *g, const QWidget *w) const
{
    const Couleurs &c = teintes();
    switch (e) {
    case CE_Splitter:
        g->fillRect(o->rect, c.trait);
        return;
    case CE_TabBarTabShape:
        if (!ongletsDeDialogue(w))
            return formeOnglet(o, g, w);
        if (o->state & State_Selected) {
            g->fillRect(o->rect, c.fond);
            g->fillRect(QRect(o->rect.topLeft(), QSize(o->rect.width(), 2)), c.accent);
        }
        return;
    case CE_TabBarTabLabel:
        if (!ongletsDeDialogue(w))
            return titreOnglet(o, g, w);
        return QProxyStyle::drawControl(e, o, g, w);
    case CE_MenuBarEmptyArea: g->fillRect(o->rect, c.barre); return;
    case CE_MenuBarItem:
        if (const auto *m = qstyleoption_cast<const QStyleOptionMenuItem *>(o)) {
            g->fillRect(m->rect, c.barre);
            if (m->state & State_Selected)
                arrondi(g, m->rect.adjusted(0, 3, 0, -2), 6, m->state & State_Sunken ? c.choix : c.survol);
            g->setPen(c.encre);
            g->drawText(m->rect, Qt::AlignCenter | Qt::TextShowMnemonic | Qt::TextSingleLine, m->text);
            return;
        }
        break;
    case CE_MenuItem:
        if (const auto *m = qstyleoption_cast<const QStyleOptionMenuItem *>(o)) {
            if (m->menuItemType == QStyleOptionMenuItem::Separator) { // avec ou sans titre
                int gauche = m->rect.left() + 8;
                if (!m->text.isEmpty()) {
                    g->setFont(m->font);
                    g->setPen(c.doux);
                    g->drawText(m->rect.adjusted(8, 0, -8, 0), Qt::AlignLeft | Qt::AlignVCenter, m->text);
                    gauche += QFontMetrics(m->font).horizontalAdvance(m->text) + 8;
                }
                g->fillRect(QRect(gauche, m->rect.center().y(), m->rect.right() - 8 - gauche, 1), c.trait);
                return;
            }
            QStyleOptionMenuItem x = *m;
            if ((x.state & State_Selected) && (x.state & State_Enabled))
                arrondi(g, x.rect, 6, c.choix);
            x.state &= ~State_Selected;
            QProxyStyle::drawControl(e, &x, g, w);
            return;
        }
        break;
    case CE_PushButtonLabel:
        if (const auto *b = qstyleoption_cast<const QStyleOptionButton *>(o); b && w && w->property(ACCENT).toBool()) {
            QStyleOptionButton x = *b;
            x.palette.setColor(QPalette::ButtonText, Qt::black);
            QFont f = g->font();
            f.setBold(true);
            g->save();
            g->setFont(f);
            QProxyStyle::drawControl(e, &x, g, w);
            g->restore();
            return;
        }
        break;
    default: break;
    }
    QProxyStyle::drawControl(e, o, g, w);
}

void Style::drawComplexControl(ComplexControl cc, const QStyleOptionComplex *o, QPainter *g, const QWidget *w) const
{
    if (cc == CC_ScrollBar) {
        const auto *b = qstyleoption_cast<const QStyleOptionSlider *>(o);
        g->fillRect(o->rect, fondDerriere(w));
        if (!b || b->maximum <= b->minimum)
            return;
        const bool vif = (o->state & State_Enabled) && (o->activeSubControls & SC_ScrollBarSlider);
        const QRectF r = QRectF(subControlRect(cc, o, SC_ScrollBarSlider, w)).adjusted(2, 2, -2, -2);
        arrondi(g, r, 3, vif ? melange(teintes().rail, teintes().doux, 0.6) : teintes().rail);
        return;
    }
    if (cc == CC_ToolButton)
        if (const auto *b = qstyleoption_cast<const QStyleOptionToolButton *>(o)) {
            QStyleOptionToolButton x = *b;
            x.features &= ~QStyleOptionToolButton::HasMenu; // sans flèche dans le coin
            QProxyStyle::drawComplexControl(cc, &x, g, w);
            return;
        }
    QProxyStyle::drawComplexControl(cc, o, g, w);
}

void Style::polish(QWidget *w)
{
    QProxyStyle::polish(w);
    if (qobject_cast<QMenu *>(w) && !w->testAttribute(Qt::WA_WState_Created))
        w->setAttribute(Qt::WA_TranslucentBackground); // coins arrondis
    if (auto *liste = qobject_cast<QAbstractItemView *>(w))
        liste->viewport()->setAttribute(Qt::WA_Hover); // la ligne grisée suit la souris
}

// --- Onglets ---

// L'onglet actif rejoint la barre d'outils du dessous.
void Style::formeOnglet(const QStyleOption *o, QPainter *g, const QWidget *w) const
{
    const auto *t = qstyleoption_cast<const QStyleOptionTab *>(o);
    if (!t)
        return;
    const Couleurs &c = teintes();
    const QRectF r = QRectF(o->rect).adjusted(0, HAUT_VIDE, 0, 0);
    constexpr double RAYON = 9;
    const auto forme = [&](double haut) {
        QPainterPath p;
        p.moveTo(r.bottomLeft());
        p.lineTo(r.left(), r.top() + RAYON);
        p.arcTo(r.left(), r.top() + haut, 2 * RAYON, 2 * (RAYON - haut), 180, -90);
        p.lineTo(r.right() - RAYON, r.top() + haut);
        p.arcTo(r.right() - 2 * RAYON, r.top() + haut, 2 * RAYON, 2 * (RAYON - haut), 90, -90);
        p.lineTo(r.bottomRight());
        p.closeSubpath();
        return p;
    };
    g->save();
    g->setRenderHint(QPainter::Antialiasing);
    if (o->state & State_Selected) {
        g->fillPath(forme(0), w && w->property(EN_RETRAIT).toBool() ? c.rail : c.accent); // trait en haut, puis l'onglet par-dessus
        g->fillPath(forme(2), c.fond);
    } else if (o->state & State_MouseOver) {
        g->fillPath(forme(0), c.survol);
    } else if (t->position != QStyleOptionTab::Beginning && t->position != QStyleOptionTab::OnlyOneTab
               && t->selectedPosition != QStyleOptionTab::PreviousIsSelected) {
        g->fillRect(QRectF(r.left(), r.top() + 10, 1, r.height() - 20), c.trait);
    }
    g->restore();
}

// Couverture et titre au milieu, sans passer sous la croix.
void Style::titreOnglet(const QStyleOption *o, QPainter *g, const QWidget *w) const
{
    const auto *t = qstyleoption_cast<const QStyleOptionTab *>(o);
    if (!t)
        return;
    const Couleurs &c = teintes();
    const bool actif = o->state & State_Selected;
    QFont f = w ? w->font() : g->font();
    if (actif)
        f.setWeight(QFont::Medium);
    const QFontMetrics m(f);
    const QRect r = o->rect.adjusted(0, HAUT_VIDE, 0, 0);
    const int droite = actif || (o->state & State_MouseOver) ? PLACE_CROIX : BORD; // la croix n'est que sur ceux-là
    const auto coupe = t->text.lastIndexOf(separation());
    // Abrégé comme si la croix y était, pour ne pas changer quand elle paraît.
    const int place = r.width() - BORD - (coupe < 0 ? droite : PLACE_CROIX) - COUVERTURE_L - ECART;
    // L'endroit garde sa place, sauf un long titre de markdown.
    const auto abreger = [&](const QString &s, int l) { return m.elidedText(s, Qt::ElideRight, std::max(0, l), Qt::TextShowMnemonic); };
    const auto large = [&](const QString &s) { return m.size(Qt::TextShowMnemonic, s).width(); };
    const QString endroit = coupe < 0 ? QString() : abreger(t->text.mid(coupe), std::max(place / 2, large(separation() + QStringLiteral("p. 1234"))));
    const QString texte = abreger(t->text.left(coupe < 0 ? t->text.size() : coupe), place - large(endroit));
    const int nom = large(texte), largeur = COUVERTURE_L + ECART + nom + large(endroit);
    const int x = r.left() + std::clamp((r.width() - largeur) / 2, BORD, std::max(BORD, r.width() - droite - largeur));
    const QRect couverture(x, r.top() + (r.height() - COUVERTURE_H) / 2, COUVERTURE_L, COUVERTURE_H);
    t->icon.paint(g, couverture);
    if (!t->icon.availableSizes().isEmpty()) { // une couverture, et non une icône au trait
        QRectF ici({}, QSizeF(t->icon.availableSizes().first()).scaled(couverture.size(), Qt::KeepAspectRatio));
        ici.moveCenter(QRectF(couverture).center());
        arrondi(g, ici.adjusted(-0.5, -0.5, 0.5, 0.5), 1.5, {}, c.rail);
    }
    g->save();
    g->setFont(f);
    g->setPen(actif ? c.encre : c.doux);
    const auto ecrire = [&](int debut, const QString &s) {
        g->drawText(QRect(x + COUVERTURE_L + ECART + debut, r.top(), std::max(0, place - debut) + 2, r.height()), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextHideMnemonic, s);
    };
    ecrire(0, texte);
    if (!endroit.isEmpty()) {
        g->setPen(c.doux);
        ecrire(nom, endroit);
    }
    g->restore();
}
