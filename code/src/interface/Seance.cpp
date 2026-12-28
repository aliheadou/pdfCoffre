#include "Seance.h"
#include <QCoreApplication>
#include <algorithm>
#include <utility>

Seance &Seance::instance()
{
    static auto *s = new Seance(QCoreApplication::instance());
    return *s;
}

Seance::Seance(QObject *parent) : QObject(parent)
{
    m_minuteur.setSingleShot(true);
    m_minuteur.setInterval(2000);
    connect(&m_minuteur, &QTimer::timeout, this, &Seance::enregistrer);
}

void Seance::demarrer()
{
    m_minuteur.stop();
    m_fermees.clear();
    m_precedente = Session::lire();
}

QVector<EtatFenetre> Seance::reprendre() { return std::exchange(m_precedente, {}); }

void Seance::noter()
{
    if (!m_minuteur.isActive()) // au plus tard 2 s après le premier changement
        m_minuteur.start();
}

void Seance::noterFermeture(const EtatFenetre &e)
{
    if (!e.coffre.isEmpty() || !e.onglets.isEmpty())
        m_fermees.append({QDateTime::currentDateTime(), e});
    enregistrer();
}

void Seance::oublier()
{
    m_precedente.clear();
    m_fermees.clear();
    Session::oublierFenetres();
    enregistrer();
}

void Seance::enregistrer()
{
    m_minuteur.stop();
    QVector<EtatFenetre> l = m_fenetres ? m_fenetres() : QVector<EtatFenetre>();
    const QDateTime limite = QDateTime::currentDateTime().addSecs(-GROUPE);
    m_fermees.erase(std::remove_if(m_fermees.begin(), m_fermees.end(), [&](const auto &f) { return f.first < limite; }), m_fermees.end());
    // De la plus récemment fermée à la plus ancienne ; rouverte entre-temps, elle ne compte plus.
    for (auto i = m_fermees.crbegin(); i != m_fermees.crend(); ++i) {
        const EtatFenetre &e = i->second;
        const bool dejaLa = std::any_of(l.cbegin(), l.cend(), [&](const EtatFenetre &x) {
            return e.coffre.isEmpty() ? std::all_of(e.onglets.begin(), e.onglets.end(), [&](const QString &o) { return x.onglets.contains(o); })
                                      : x.coffre == e.coffre;
        });
        if (!dejaLa)
            l.prepend(e);
    }
    const auto avecCoffre = [](const QVector<EtatFenetre> &x) {
        return std::any_of(x.begin(), x.end(), [](const EtatFenetre &e) { return !e.coffre.isEmpty(); });
    };
    // Rien d'ouvert (accueil seul), ou un simple PDF ouvert depuis le gestionnaire
    // de fichiers : la séance avec des coffres reste celle à reprendre.
    if (l.isEmpty() || (!avecCoffre(l) && avecCoffre(Session::lire())))
        return;
    Session::ecrire(l);
}
