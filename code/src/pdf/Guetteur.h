#pragma once
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>

// Prévient quand un des PDF ouverts change, disparaît ou revient. Un seul pour
// toute l'application : le nombre de surveillances est limité par le système.
class Guetteur : public QObject
{
    Q_OBJECT
public:
    static Guetteur &instance();
    void suivre(const QString &fichier); // autant d'oublier() que de suivre()
    void oublier(const QString &fichier);

signals:
    void change(const QString &fichier); // peut-être : au destinataire de vérifier

private:
    Guetteur();
    void noter(const QString &fichier);
    void armer(const QString &fichier);

    QFileSystemWatcher m_veille;
    QHash<QString, int> m_suivis;
    QSet<QString> m_changes;
    QTimer m_groupe;
};
