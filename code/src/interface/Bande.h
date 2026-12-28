#pragma once
#include "Theme.h"
#include <QPainter>
#include <QWidget>

// Surface unie, d'une couleur du thème : elle suit le clair et le sombre.
class Bande : public QWidget
{
public:
    Bande(QColor Couleurs::*couleur, QWidget *parent) : QWidget(parent), m_couleur(couleur) {}
    static Bande *filet(QWidget *parent) // séparation d'un pixel
    {
        auto *b = new Bande(&Couleurs::trait, parent);
        b->setFixedHeight(1);
        return b;
    }

protected:
    void paintEvent(QPaintEvent *) override { QPainter(this).fillRect(rect(), Theme::couleurs().*m_couleur); }

private:
    QColor Couleurs::*m_couleur;
};
