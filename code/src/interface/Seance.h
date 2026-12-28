#pragma once
#include "reglages/Session.h"
#include <QDateTime>
#include <QObject>
#include <QTimer>
#include <functional>

// Retient les fenêtres ouvertes, pour le bouton « Reprendre » du prochain
// lancement. Enregistré peu après chaque changement et à chaque fermeture.
class Seance : public QObject
{
    Q_OBJECT
public:
    static Seance &instance();

    void demarrer(); // lit la séance précédente ; à appeler une fois, au lancement
    const QVector<EtatFenetre> &precedente() const { return m_precedente; }
    QVector<EtatFenetre> reprendre(); // la rend, et ne la propose plus

    void definirFenetres(std::function<QVector<EtatFenetre>()> fenetres) { m_fenetres = std::move(fenetres); }
    void noter(); // un changement : enregistre sous peu
    void noterFermeture(const EtatFenetre &e);
    void enregistrer();
    void oublier(); // la précédente et les fenêtres fermées ; celles qui sont ouvertes restent notées

private:
    explicit Seance(QObject *parent);
    // Des fenêtres fermées à la suite, juste avant la fin du programme,
    // forment une même séance (« Quitter » du dock les ferme une à une).
    static constexpr int GROUPE = 30; // secondes

    std::function<QVector<EtatFenetre>()> m_fenetres;
    QVector<EtatFenetre> m_precedente;
    QVector<std::pair<QDateTime, EtatFenetre>> m_fermees;
    QTimer m_minuteur;
};
