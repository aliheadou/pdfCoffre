#pragma once
#include <QObject>
#include <QStringList>
#include <QThread>
#include <QVector>

// État d'un dossier, relevé juste avant de le lire.
struct Repere {
    QString chemin;
    quint64 appareil = 0, inode = 0; // inode nul : pas de dossier à cet endroit
    qint64 change = 0, lu = 0;       // dernier changement, et moment du relevé (ns)
    static Repere de(const QString &chemin);
    bool memeDossier(const Repere &r) const { return appareil == r.appareil && inode == r.inode; }
};

// Prévient quand le contenu d'un dossier suivi change. Ne fait que lire.
// Un seul pour toutes les fenêtres, car le nombre de surveillances est limité
// par Ubuntu ; dans son propre fil, pour qu'un disque lent ne fige rien.
class Veilleur : public QObject
{
    Q_OBJECT
public:
    static Veilleur &instance();
    ~Veilleur() override;

    // Remplace ce que suivait cet abonné. Un dossier qui a changé depuis son
    // repère est signalé aussitôt : rien ne se perd entre lecture et surveillance.
    // Au-delà du plafond, « autres » est abandonné en premier, sans erreur.
    void suivre(const QObject *abonne, const QVector<Repere> &principaux, const QVector<Repere> &autres);

    // Pour les essais.
    QStringList suivis() const;
    void definirPlafond(int nombre);

signals:
    void change(const QStringList &dossiers); // au plus une fois par seconde pour chacun

private:
    class Guet;
    explicit Veilleur(QObject *parent);
    void arreter();
    QThread m_fil;
    Guet *m_guet;
};
