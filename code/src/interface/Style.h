#pragma once
#include <QColor>
#include <QProxyStyle>

// Dessin de tous les éléments de l'interface, avec les couleurs du thème du
// moment. Ce qui n'est pas redessiné ici vient du style Fusion de Qt.
class Style : public QProxyStyle
{
    Q_OBJECT
public:
    Style();

    static constexpr int HAUT_ONGLETS = 44;
    static constexpr char ACCENT[] = "accent"; // propriété d'un bouton principal
    static constexpr char EN_RETRAIT[] = "enRetrait"; // propriété des onglets du côté inactif
    static constexpr char SANS_ANIMATION[] = "sansAnimation"; // propriété d'une barre d'onglets
    // Entre le nom d'un fichier ouvert plusieurs fois et l'endroit affiché : faute
    // de place, c'est le nom qui est abrégé.
    static QString separation() { return QStringLiteral(" · "); }
    static constexpr char FOND[] = "fond";     // couleur derrière une barre de défilement, si elle est particulière

    static QColor melange(const QColor &a, const QColor &b, double part);
    static void arrondi(QPainter *g, const QRectF &r, double rayon, const QColor &fond, const QColor &bord = {}, double epaisseur = 1);
    static void chevron(QPainter *g, const QRectF &r, Qt::ArrowType sens, const QColor &couleur);

    int pixelMetric(PixelMetric m, const QStyleOption *o, const QWidget *w) const override;
    int styleHint(StyleHint h, const QStyleOption *o, const QWidget *w, QStyleHintReturn *r) const override;
    QSize sizeFromContents(ContentsType t, const QStyleOption *o, const QSize &s, const QWidget *w) const override;
    QRect subElementRect(SubElement e, const QStyleOption *o, const QWidget *w) const override;
    QRect subControlRect(ComplexControl c, const QStyleOptionComplex *o, SubControl s, const QWidget *w) const override;
    QIcon standardIcon(StandardPixmap i, const QStyleOption *o, const QWidget *w) const override;
    void drawPrimitive(PrimitiveElement e, const QStyleOption *o, QPainter *g, const QWidget *w) const override;
    void drawControl(ControlElement e, const QStyleOption *o, QPainter *g, const QWidget *w) const override;
    void drawComplexControl(ComplexControl c, const QStyleOptionComplex *o, QPainter *g, const QWidget *w) const override;
    void polish(QWidget *w) override;
    using QProxyStyle::polish;

private:
    void formeOnglet(const QStyleOption *o, QPainter *g, const QWidget *w) const;
    void titreOnglet(const QStyleOption *o, QPainter *g, const QWidget *w) const;
};
