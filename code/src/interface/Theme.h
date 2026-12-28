#pragma once
#include <QColor>
#include <QDBusVariant>
#include <QObject>
#include <QPalette>

class QMenu;

// Couleurs de l'interface.
struct Couleurs {
    QColor cote;    // panneau de gauche, dialogues
    QColor barre;   // rangée des onglets
    QColor fond;    // outils du PDF, sommaire, onglet actif
    QColor creux;   // champs de saisie
    QColor vue;     // autour des pages
    QColor encre, doux; // textes et icônes
    QColor trait;   // séparations et repères
    QColor choix, survol; // ligne choisie, ligne sous la souris
    QColor rail;    // barres de progression et de défilement
    QColor accent;
    // Dans les fichiers markdown : liens et appels (« callouts »).
    QColor lien, bleu, vert, jaune, rouge, violet;
};

// Les réglages d'apparence, indépendants et mémorisés : les couleurs de
// l'interface, l'inversion des pages, la largeur du texte des markdown.
// Communs à toutes les fenêtres.
class Theme : public QObject
{
    Q_OBJECT
public:
    enum Interface { Ubuntu, Claire, Sombre };
    static Theme &instance();

    void demarrer(); // lit les réglages et suit Ubuntu ; à appeler au lancement

    Interface reglage() const { return m_reglage; }
    void definirInterface(Interface reglage);
    bool sombre() const { return m_reglage == Sombre || (m_reglage == Ubuntu && m_ubuntuSombre); }
    void definirUbuntu(bool sombre); // ce que dit le bureau
    static const Couleurs &couleurs(); // du moment
    // Tant qu'il existe, ce sont les couleurs claires : pour dessiner sur du papier.
    struct Papier {
        Papier() { ++s_papier; }
        ~Papier() { --s_papier; }
        Q_DISABLE_COPY_MOVE(Papier)
    };
    static QPalette palettePapier();

    bool pagesInversees() const { return m_inversees; }
    void definirPagesInversees(bool oui);

    // Texte des markdown : dans une colonne au milieu, ou sur toute la largeur.
    bool ligneLisible() const { return m_lisible; }
    void definirLigneLisible(bool oui);

    // Barre de menu en haut des fenêtres ; la touche Alt la cache ou la montre.
    bool barreMenu() const { return m_barreMenu; }
    void definirBarreMenu(bool oui);

    // Bouton « Apparence » : le menu suit l'état au moment où il s'ouvre.
    static QMenu *menu(QWidget *parent);

signals:
    void pagesChangees(bool inversees);
    void ligneLisibleChangee(bool oui);
    void barreMenuChangee(bool oui);

private slots:
    void bureauChange(const QString &groupe, const QString &cle, const QDBusVariant &valeur);

private:
    explicit Theme(QObject *parent);
    void interrogerBureau();
    void appliquer();
    void enregistrer() const;

    static int s_papier;
    Interface m_reglage = Ubuntu;
    bool m_ubuntuSombre = false, m_inversees = false, m_lisible = false, m_barreMenu = true;
};
