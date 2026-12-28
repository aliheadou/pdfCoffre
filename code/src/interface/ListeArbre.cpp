#include "ListeArbre.h"
#include "Fiches.h"
#include "Icones.h"
#include "Style.h"
#include "Theme.h"
#include <QHeaderView>
#include <QMouseEvent>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <algorithm>
#include <utility>

namespace {
constexpr int BORD = 8;    // de part et d'autre des lignes
constexpr int PAS = 16;    // d'un niveau au suivant
constexpr int CHEVRON = 14;
constexpr int COUVERTURE_L = 23, COUVERTURE_H = 32;
constexpr int DROITE = 8;  // dans la ligne
constexpr int INTERLIGNE = 3; // entre le nom et l'avancement
constexpr int COMPTE = 56; // place de « 112 / 240 », pour des barres de même longueur

// L'en-tête de Qt ne sert ici que de marge au-dessus des lignes.
class Marge : public QHeaderView
{
public:
    Marge(int hauteur, QPalette::ColorRole fond, QWidget *parent) : QHeaderView(Qt::Horizontal, parent)
    {
        setFixedHeight(hauteur);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        viewport()->setBackgroundRole(fond);
        setStretchLastSection(false);
        setMinimumSectionSize(10);
    }

protected:
    void paintEvent(QPaintEvent *) override {}
};

class Hauteur : public QStyledItemDelegate
{
public:
    explicit Hauteur(ListeArbre *liste) : QStyledItemDelegate(liste), m_liste(liste) {}
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &i) const override { return {50, m_liste->hauteur(i)}; }

private:
    const ListeArbre *m_liste;
};

QFont fois(QFont f, double k)
{
    if (f.pixelSize() > 0)
        f.setPixelSize(std::max(1, qRound(f.pixelSize() * k)));
    else
        f.setPointSizeF(f.pointSizeF() * k);
    return f;
}
} // namespace

ListeArbre::ListeArbre(Genre genre, QWidget *parent) : QTreeWidget(parent), m_genre(genre)
{
    const auto fond = genre == Sommaire ? QPalette::Base : QPalette::Window;
    setHeader(new Marge(genre == Sommaire ? 8 : 4, fond, this));
    setColumnCount(2);
    header()->setSectionResizeMode(0, QHeaderView::Stretch);
    setColumnHidden(1, true);
    setIndentation(PAS);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel); // les lignes n'ont pas toutes la même hauteur
    setItemDelegate(new Hauteur(this));
    viewport()->setBackgroundRole(fond);
    mesurer();
    if (genre == Fichiers)
        connect(&Fiches::instance(), &Fiches::change, viewport(), qOverload<>(&QWidget::update));
}

void ListeArbre::mesurer()
{
    m_petit = fois(font(), 11.5 / 14);
    m_etiquette = fois(font(), 10.0 / 14);
    m_etiquette.setWeight(QFont::DemiBold);
    m_numero = fois(font(), 13.0 / 14);
    const int h = fontMetrics().height();
    m_ligne = std::max(28, h + 8);
    const int petit = QFontMetrics(m_petit).height();
    m_fiche = std::max(COUVERTURE_H + 8, h + INTERLIGNE + petit + 4);
    m_passage = 2 * petit + 10;
    m_secondaire = petit + 10;
}

void ListeArbre::changeEvent(QEvent *e)
{
    QTreeWidget::changeEvent(e);
    if (e->type() == QEvent::FontChange) {
        mesurer();
        scheduleDelayedItemsLayout();
    }
}

int ListeArbre::hauteur(const QModelIndex &index) const
{
    const QModelIndex i = index.siblingAtColumn(0);
    return i.data(RoleFichier).isValid() ? m_fiche : i.data(RoleExtrait).isValid() ? m_passage : i.data(RolePetite).toBool() ? m_secondaire : m_ligne;
}

int ListeArbre::niveau(const QModelIndex &i) const
{
    int n = 0;
    for (QModelIndex p = i.parent(); p.isValid() && p != rootIndex(); p = p.parent())
        ++n;
    return n;
}

int ListeArbre::debut(int niveau) const { return BORD + (m_genre == Sommaire ? 4 : 6) + niveau * PAS; }

void ListeArbre::drawRow(QPainter *g, const QStyleOptionViewItem &o, const QModelIndex &index) const
{
    const QModelIndex i = index.siblingAtColumn(0);
    const Couleurs &c = Theme::couleurs();
    const QRect ligne(BORD, o.rect.top(), viewport()->width() - 2 * BORD, o.rect.height());
    const bool choisi = selectionModel()->isSelected(i), active = i.flags() & Qt::ItemIsEnabled;
    if (choisi)
        Style::arrondi(g, ligne, 6, c.choix);
    else if (active && m_survol == i)
        Style::arrondi(g, ligne, 6, c.survol);

    const int n = niveau(i), x = debut(n);
    for (int k = 0; k < n; ++k) // repères des dossiers qui contiennent cette ligne
        g->fillRect(QRect(debut(k) + CHEVRON / 2, ligne.top(), 1, ligne.height()), c.trait);

    QColor encre = active ? c.encre : c.doux;
    if (const QVariant v = i.data(RoleOpacite); v.isValid())
        encre = Style::melange(c.cote, encre, v.toDouble());
    QFont nom = font();
    if (const QVariant f = i.data(Qt::FontRole); f.isValid())
        nom = f.value<QFont>().resolve(nom);
    if (choisi)
        nom.setWeight(QFont::Medium);
    const QRect r(x, ligne.top(), ligne.right() + 1 - DROITE - x, ligne.height());
    if (i.data(RoleFichier).isValid())
        return dessinerFichier(g, r, i, nom, encre);
    if (i.data(RoleExtrait).isValid())
        return dessinerPassage(g, r, i);
    if (i.data(RolePetite).toBool()) {
        g->setFont(m_petit);
        g->setPen(c.doux);
        g->drawText(r, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(m_petit).elidedText(i.data().toString(), Qt::ElideRight, r.width()));
        return;
    }

    if (model()->hasChildren(i))
        Style::chevron(g, QRectF(x, r.top(), CHEVRON, r.height()), isExpanded(i) ? Qt::DownArrow : Qt::RightArrow, c.doux);
    QRect texte = r.adjusted(CHEVRON + 6, 0, 0, 0);
    if (const QString d = i.siblingAtColumn(1).data().toString(); !d.isEmpty()) {
        const QFont &f = m_genre == Sommaire ? m_numero : m_etiquette;
        g->setFont(f);
        g->setPen(c.doux);
        g->drawText(texte, Qt::AlignRight | Qt::AlignVCenter, d);
        texte.setRight(texte.right() - QFontMetrics(f).horizontalAdvance(d) - 8);
    }
    g->setFont(nom);
    g->setPen(encre);
    g->drawText(texte, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(nom).elidedText(i.data().toString(), Qt::ElideRight, texte.width()));
}

// La page, puis l'extrait, sur deux lignes ; les mots trouvés ressortent.
void ListeArbre::dessinerPassage(QPainter *g, const QRect &r, const QModelIndex &i) const
{
    const Couleurs &c = Theme::couleurs();
    const QString titre = QFontMetrics(m_petit).elidedText(i.data().toString(), Qt::ElideRight, r.width() * 2 / 3) + QStringLiteral("   ");
    const auto format = [](qsizetype debut, qsizetype longueur, const QColor &couleur, int graisse) {
        QTextLayout::FormatRange f;
        f.start = int(debut);
        f.length = int(longueur);
        f.format.setForeground(couleur);
        f.format.setFontWeight(graisse);
        return f;
    };
    QList<QTextLayout::FormatRange> formats{format(0, titre.size(), c.accent, QFont::DemiBold)};
    for (const auto &[debut, longueur] : i.data(RoleMots).value<QVector<std::pair<int, int>>>())
        formats << format(titre.size() + debut, longueur, c.encre, QFont::Bold);
    QTextLayout l(titre + i.data(RoleExtrait).toString(), m_petit);
    l.setFormats(formats);
    l.beginLayout();
    const int h = QFontMetrics(m_petit).height();
    for (int n = 0; n < 2; ++n)
        if (QTextLine ligne = l.createLine(); ligne.isValid()) {
            ligne.setLineWidth(r.width());
            ligne.setPosition({0, double(n * h)});
        }
    l.endLayout();
    g->setPen(c.doux);
    l.draw(g, QPointF(r.left(), r.top() + (r.height() - 2 * h) / 2.0));
}

// Couverture, puis le nom et son type, et l'avancement dessous.
void ListeArbre::dessinerFichier(QPainter *g, const QRect &r, const QModelIndex &i, const QFont &nom, const QColor &encre) const
{
    const Couleurs &c = Theme::couleurs();
    const QRect place(r.left(), r.top() + (r.height() - COUVERTURE_H) / 2, COUVERTURE_L, COUVERTURE_H);
    Fiches::Fiche f;
    if (i.data(RolePdf).toBool()) {
        f = Fiches::instance().de(i.data(RoleFichier).toString(), i.data(RoleVersion).toLongLong());
        QSizeF t = f.couverture.isNull() ? QSizeF(210, 297) : QSizeF(f.couverture.size());
        t.scale(place.size(), Qt::KeepAspectRatio);
        QRectF ici({}, t);
        ici.moveCenter(QRectF(place).center());
        g->save();
        g->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        if (f.couverture.isNull())
            g->fillRect(ici, c.survol);
        else
            g->drawImage(ici, f.couverture);
        g->restore();
        Style::arrondi(g, ici.adjusted(-0.5, -0.5, 0.5, 0.5), 1.5, {}, c.rail);
    } else {
        icone(QStringLiteral("document")).paint(g, QRect(place.center() - QPoint(8, 8), QSize(18, 18)));
    }

    QRect texte = r.adjusted(COUVERTURE_L + 9, 0, 0, 0);
    const QString detail = i.data(RoleDetail).toString();
    const QFontMetrics mn(nom), mp(m_petit);
    QRect l1 = texte;
    if (f.entamee() || !detail.isEmpty()) {
        const int h1 = mn.height(), h2 = mp.height();
        l1 = QRect(texte.left(), texte.top() + (texte.height() - h1 - INTERLIGNE - h2) / 2 + 1, texte.width(), h1);
        const QRect l2(l1.left(), l1.top() + h1 + INTERLIGNE, l1.width(), h2);
        g->setFont(m_petit);
        g->setPen(c.doux);
        if (!detail.isEmpty()) {
            g->drawText(l2, Qt::AlignLeft | Qt::AlignVCenter, mp.elidedText(detail, Qt::ElideMiddle, l2.width()));
        } else {
            const QString compte = tr("%1 / %2").arg(f.page + 1).arg(f.pages);
            g->drawText(l2, Qt::AlignRight | Qt::AlignVCenter, compte);
            const int droite = std::max(COMPTE, mp.horizontalAdvance(compte)) + 8;
            const QRectF rail(l2.left(), l2.top() + (h2 - 3) / 2, l2.width() - droite, 3);
            if (rail.width() > 12) {
                Style::arrondi(g, rail, 1.5, c.rail);
                Style::arrondi(g, {rail.topLeft(), QSizeF(std::max(3.0, rail.width() * (f.page + 1) / f.pages), 3)}, 1.5, c.accent);
            }
        }
    }
    if (const QString type = i.siblingAtColumn(1).data().toString(); !type.isEmpty()) {
        g->setFont(m_etiquette);
        g->setPen(c.doux);
        g->drawText(l1, Qt::AlignRight | Qt::AlignVCenter, type);
        l1.setRight(l1.right() - QFontMetrics(m_etiquette).horizontalAdvance(type) - 8);
    }
    g->setFont(nom);
    g->setPen(encre);
    g->drawText(l1, Qt::AlignLeft | Qt::AlignVCenter, mn.elidedText(i.data().toString(), Qt::ElideRight, l1.width()));
}

// --- Souris : toute la ligne répond, repères et couverture compris ---

void ListeArbre::survoler(const QModelIndex &i)
{
    if (m_survol == i)
        return;
    m_survol = i;
    viewport()->update();
}

bool ListeArbre::viewportEvent(QEvent *e)
{
    if (e->type() == QEvent::HoverMove || e->type() == QEvent::HoverEnter)
        survoler(indexAt(static_cast<QHoverEvent *>(e)->position().toPoint()).siblingAtColumn(0));
    else if (e->type() == QEvent::HoverLeave || e->type() == QEvent::Leave)
        survoler({});
    return QTreeWidget::viewportEvent(e);
}

bool ListeArbre::surChevron(const QPoint &p) const
{
    const QModelIndex i = indexAt(p).siblingAtColumn(0);
    if (!i.isValid() || !model()->hasChildren(i) || i.data(RoleFichier).isValid())
        return false;
    const int x = debut(niveau(i));
    return p.x() >= x - 5 && p.x() < x + CHEVRON + 4;
}

// Qt ignore les clics à gauche du texte d'une ligne : on les y ramène.
static QMouseEvent dansLaLigne(const QTreeWidget *a, const QMouseEvent *e)
{
    QPointF p = e->position();
    if (const QModelIndex i = a->indexAt(p.toPoint()).siblingAtColumn(0); i.isValid())
        p.setX(std::max<double>(p.x(), a->visualRect(i).left() + 1));
    return QMouseEvent(e->type(), p, e->scenePosition(), e->globalPosition(), e->button(), e->buttons(), e->modifiers(), e->pointingDevice());
}

void ListeArbre::mousePressEvent(QMouseEvent *e)
{
    if (m_genre == Sommaire && e->button() != Qt::LeftButton)
        return; // le titre en évidence reste celui de la page affichée
    m_chevron = e->button() == Qt::LeftButton && surChevron(e->position().toPoint());
    if (m_chevron) {
        const QModelIndex i = indexAt(e->position().toPoint()).siblingAtColumn(0);
        setExpanded(i, !isExpanded(i));
        return;
    }
    QMouseEvent x = dansLaLigne(this, e);
    QTreeWidget::mousePressEvent(&x);
}

void ListeArbre::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_genre == Sommaire && e->button() == Qt::MiddleButton) {
        if (auto *i = itemAt(e->position().toPoint()))
            emit clicMolette(i);
        return;
    }
    if (std::exchange(m_chevron, false))
        return;
    QMouseEvent x = dansLaLigne(this, e);
    QTreeWidget::mouseReleaseEvent(&x);
}

void ListeArbre::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (surChevron(e->position().toPoint()))
        return mousePressEvent(e);
    QMouseEvent x = dansLaLigne(this, e);
    QTreeWidget::mouseDoubleClickEvent(&x);
}
