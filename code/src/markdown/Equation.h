#pragma once
#include <QPointF>
#include <QString>
#include <memory>

class QColor;
class QPainter;

// Une équation LaTeX mise en forme, prête à dessiner. Mesures en pixels.
// À n'utiliser que dans le fil de l'interface.
class Equation
{
public:
    // Nul si MicroTeX ne la reconnaît pas en entier : elle est alors à montrer telle quelle.
    // centree : écrite $$…$$, en grand. Plus large que largeurMax, elle est coupée
    // entre ses termes, puis réduite s'il le faut ; 0 : sans limite.
    static std::shared_ptr<const Equation> lire(const QString &code, bool centree, double taille, double largeurMax = 0);

    double largeur() const;
    double hauteur() const;    // au-dessus de la ligne d'écriture
    double profondeur() const; // au-dessous
    void dessiner(QPainter *g, const QPointF &depart, const QColor &couleur) const; // depart : sur la ligne d'écriture

private:
    struct Forme;
    std::shared_ptr<const Forme> m_forme;
    double m_taille = 0;
};
