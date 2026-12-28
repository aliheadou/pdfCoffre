#pragma once
#include <QObject>
#include <QStringList>

class Fenetre;
class QLocalServer;
class QLockFile;

// Une seule instance du programme : un second lancement transmet sa demande
// au premier, puis se termine.
class Programme : public QObject
{
    Q_OBJECT
public:
    explicit Programme(QObject *parent = nullptr);
    ~Programme() override;

    // Vrai si un programme déjà lancé s'en charge. Sinon, celui-ci devient l'instance unique.
    bool transmettre(const QStringList &fichiers);
    // Sans fichier : l'accueil. Avec : directement les PDF.
    // Rend la fenêtre à regarder.
    static Fenetre *ouvrir(const QStringList &fichiers);

private:
    void ecouter();

    QLocalServer *m_serveur = nullptr;
    QLockFile *m_verrou = nullptr;
};
