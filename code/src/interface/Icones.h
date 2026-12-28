#pragma once
#include <QIcon>
#include <QString>

class QPainter;
class QToolButton;
class QWidget;

// Icône au trait, dans la couleur atténuée du thème du moment, ou dans celle du
// texte si elle est « forte » ou si son bouton est enfoncé.
QIcon icone(const QString &nom, bool forte = false);

// La même, dans une couleur choisie.
void dessinerIcone(QPainter *g, const QRectF &place, const QString &nom, const QColor &couleur);

// Bouton carré d'une barre d'outils ; il ne prend pas le clavier.
QToolButton *boutonOutil(const QString &nom, const QString &aide, QWidget *parent);
