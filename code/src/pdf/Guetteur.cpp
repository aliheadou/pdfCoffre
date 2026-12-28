#include "Guetteur.h"
#include <QFileInfo>
#include <QGuiApplication>
#include <utility>

Guetteur &Guetteur::instance()
{
    static auto *g = new Guetteur; // jamais détruit avant l'application
    return *g;
}

Guetteur::Guetteur() : QObject(qApp)
{
    // LaTeX écrit par petits morceaux : une vérification au plus toutes les 200 ms.
    m_groupe.setSingleShot(true);
    m_groupe.setInterval(200);
    connect(&m_groupe, &QTimer::timeout, this, [this] {
        const auto changes = std::exchange(m_changes, {});
        for (const QString &f : changes) {
            armer(f); // avant de prévenir, pour ne manquer aucune écriture
            emit change(f);
        }
    });
    connect(&m_veille, &QFileSystemWatcher::fileChanged, this, &Guetteur::noter);
    // Le dossier signale un fichier effacé puis recréé.
    connect(&m_veille, &QFileSystemWatcher::directoryChanged, this, [this](const QString &dossier) {
        for (auto i = m_suivis.constBegin(); i != m_suivis.constEnd(); ++i)
            if (QFileInfo(i.key()).path() == dossier)
                noter(i.key());
    });
    // Au retour dans l'application : utile là où le système ne prévient pas
    // (dossier réseau, disque remonté).
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState e) {
        if (e == Qt::ApplicationActive)
            for (auto i = m_suivis.constBegin(); i != m_suivis.constEnd(); ++i)
                noter(i.key());
    });
}

void Guetteur::suivre(const QString &fichier)
{
    if (++m_suivis[fichier] == 1)
        armer(fichier);
}

void Guetteur::oublier(const QString &fichier)
{
    const auto i = m_suivis.find(fichier);
    if (i == m_suivis.end() || --*i > 0)
        return;
    m_suivis.erase(i);
    m_changes.remove(fichier);
    const QString dossier = QFileInfo(fichier).path();
    bool utile = false;
    for (auto s = m_suivis.constBegin(); s != m_suivis.constEnd() && !utile; ++s)
        utile = QFileInfo(s.key()).path() == dossier;
    if (m_veille.files().contains(fichier))
        m_veille.removePath(fichier);
    if (!utile && m_veille.directories().contains(dossier))
        m_veille.removePath(dossier);
}

void Guetteur::noter(const QString &fichier)
{
    m_changes.insert(fichier);
    if (!m_groupe.isActive())
        m_groupe.start();
}

void Guetteur::armer(const QString &fichier)
{
    if (!m_suivis.contains(fichier))
        return;
    const QString dossier = QFileInfo(fichier).path();
    if (!m_veille.directories().contains(dossier) && QFileInfo::exists(dossier))
        m_veille.addPath(dossier);
    // Toujours reprise : un fichier remplacé garde son nom, mais Qt surveille
    // encore l'ancien.
    if (m_veille.files().contains(fichier))
        m_veille.removePath(fichier);
    if (QFileInfo::exists(fichier))
        m_veille.addPath(fichier);
}
