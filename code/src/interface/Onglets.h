#pragma once
#include <QTabWidget>

class Bande;
class Repere;

// Onglets de même largeur, qui se partagent toute la place. Les icônes
// générales peuvent s'y loger à gauche. Une fenêtre en montre un jeu, ou deux
// côte à côte ; un onglet se tire alors de l'un à l'autre à la souris. S'il n'y
// en a qu'un, un onglet tiré sous la barre propose de couper la fenêtre.
class Onglets : public QTabWidget
{
    Q_OBJECT
public:
    explicit Onglets(QWidget *parent = nullptr);

    // Des deux côtés d'une fenêtre, seul l'actif porte le trait orange.
    // enHaut : au-dessus des pages, faute d'onglets (plein écran).
    void montrerActif(bool actif, bool enHaut);
    void definirInvite(const QString &texte) { m_invite = texte; } // montrée quand il n'y a aucun onglet

    // L'autre jeu d'onglets, où les siens peuvent être déposés ; nullptr : il est seul.
    void definirVoisin(Onglets *voisin);
    Onglets *voisin() const { return m_voisin; }
    // Rang que prendrait un onglet lâché à cet endroit de l'écran ; au-dessus des pages : le dernier.
    int rangSous(const QPoint &ecran) const;
    int moitieSous(const QPoint &ecran) const; // 0 : à gauche, 1 : à droite
    void montrerRepere(const QPoint &ecran); // là où il se poserait
    void cacherRepere();

signals:
    void depose(QWidget *onglet, int rang); // sur le voisin
    void coupe(QWidget *onglet, int moitie); // faute de voisin, sur les pages

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *e) override;

private:
    bool surLaBarre(const QPoint &ecran) const;

    Bande *m_trait;
    Repere *m_repere;
    Onglets *m_voisin = nullptr;
    QString m_invite;
};
