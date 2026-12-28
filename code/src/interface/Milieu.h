#pragma once
#include <QObject>
#include <functional>

class QSplitter;
class QWidget;

// Repère du milieu d'une barre de division. Pendant qu'elle est tirée, un trait
// montre où les deux moitiés donnent la même largeur aux pages ; la barre s'y
// arrête quand elle passe tout près. Un double-clic l'y remet.
class Milieu : public QObject
{
    Q_OBJECT
public:
    static constexpr int PORTEE = 12; // pixels

    // place : largeur de la moitié de gauche quand la barre est au milieu.
    // À créer avant de se connecter à QSplitter::splitterMoved, pour recevoir la place corrigée.
    Milieu(QSplitter *barre, std::function<int()> place);
    const QWidget *repere() const { return m_repere; } // nul tant qu'il n'a pas servi

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    bool deplacer(int place); // faux : une moitié ne peut pas être si étroite
    void suivre();
    void cacher();

    QSplitter *m_barre;
    std::function<int()> m_place;
    QWidget *m_repere = nullptr;
    bool m_tiree = false;
};
