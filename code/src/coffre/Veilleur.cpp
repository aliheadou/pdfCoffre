#include "coffre/Veilleur.h"
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QFile>
#include <QFileSystemWatcher>
#include <QHash>
#include <QSet>
#include <QTimer>
#include <algorithm>
#include <ctime>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr int PLAFOND = 4000;  // sur les 65 536 d'Ubuntu, partagées avec les autres programmes
constexpr int ATTENTE = 300;   // ms : regroupe les changements rapprochés
constexpr int ECART = 1000;    // ms entre deux annonces d'un même dossier
constexpr int TIC = 100;       // ms
constexpr int REFUS = 30000;   // ms avant de réessayer, si Ubuntu refuse

qint64 ns(const timespec &t) { return qint64(t.tv_sec) * 1000000000 + t.tv_nsec; }
} // namespace

Repere Repere::de(const QString &chemin)
{
    Repere r;
    r.chemin = chemin;
    // Même horloge que celle des dates de fichiers.
    timespec t{};
    clock_gettime(CLOCK_REALTIME_COARSE, &t);
    r.lu = ns(t);
    struct stat s{};
    if (::stat(QFile::encodeName(chemin).constData(), &s) == 0 && S_ISDIR(s.st_mode)) {
        r.appareil = s.st_dev;
        r.inode = s.st_ino;
        r.change = ns(s.st_ctim);
    }
    return r;
}

// Vit dans le fil du veilleur.
class Veilleur::Guet : public QObject
{
public:
    explicit Guet(Veilleur *v) : m_veilleur(v), m_tic(new QTimer(this))
    {
        m_horloge.start();
        m_tic->setInterval(TIC);
        connect(m_tic, &QTimer::timeout, this, [this] { annoncer(); });
    }

    void suivre(quintptr abonne, const QVector<Repere> &principaux, const QVector<Repere> &autres)
    {
        Abonne a;
        QSet<QString> avant;
        if (const auto i = m_abonnes.constFind(abonne); i != m_abonnes.constEnd())
            for (const auto *l : {&i->principaux, &i->autres})
                avant.unite(QSet<QString>(l->begin(), l->end()));
        for (const Repere &r : principaux)
            a.principaux << r.chemin;
        for (const Repere &r : autres)
            a.autres << r.chemin;
        if (principaux.isEmpty() && autres.isEmpty())
            m_abonnes.remove(abonne);
        else
            m_abonnes.insert(abonne, a);
        ajuster();
        for (const auto *l : {&principaux, &autres})
            for (const Repere &r : *l) {
                if (avant.contains(r.chemin))
                    continue;
                avant.insert(r.chemin);
                const Repere ici = Repere::de(r.chemin);
                if (!ici.memeDossier(r) || ici.change != r.change || ici.change >= r.lu)
                    noter(r.chemin);
            }
    }

    void definirPlafond(int n)
    {
        m_plafond = n;
        ajuster();
    }
    QStringList suivis() const { return m_poses.keys(); }

private:
    struct Abonne { QStringList principaux, autres; };

    void ajuster()
    {
        QSet<QString> voulus;
        for (const auto liste : {&Abonne::principaux, &Abonne::autres})
            for (const Abonne &a : std::as_const(m_abonnes))
                for (const QString &c : a.*liste)
                    if (voulus.size() < m_plafond)
                        voulus.insert(c);
        m_voulus = voulus;
        for (const QString &c : m_poses.keys())
            if (!voulus.contains(c))
                retirer(c);
        m_annonces.removeIf([&](const auto &i) { return !voulus.contains(i.key()); });
        for (const QString &c : std::as_const(voulus))
            if (!m_poses.contains(c))
                poser(c);
    }

    void retirer(const QString &chemin)
    {
        m_poses.remove(chemin);
        m_qt->removePath(chemin);
    }

    bool poser(const QString &chemin)
    {
        const Repere r = Repere::de(chemin);
        if (!r.inode || !m_refus.hasExpired() || ::access(QFile::encodeName(chemin).constData(), R_OK) != 0)
            return false;
        if (!m_qt) {
            // Sans inotify, Qt relirait tous les dossiers chaque seconde : mieux vaut s'en passer.
            const int essai = ::inotify_init1(IN_CLOEXEC);
            if (essai < 0) {
                m_refus.setRemainingTime(REFUS);
                return false;
            }
            ::close(essai);
            m_qt = new QFileSystemWatcher(this);
            connect(m_qt, &QFileSystemWatcher::directoryChanged, this, [this](const QString &c) { noter(c); });
        }
        if (!m_qt->addPath(chemin)) {
            if (Repere::de(chemin).inode) // sinon il vient de disparaître
                m_refus.setRemainingTime(REFUS);
            return false;
        }
        m_poses.insert(chemin, r);
        return true;
    }

    void noter(const QString &chemin)
    {
        if (m_attente.contains(chemin))
            return;
        const qint64 t = m_horloge.elapsed();
        const auto derniere = m_annonces.constFind(chemin);
        m_attente.insert(chemin, derniere == m_annonces.constEnd() ? t + ATTENTE : std::max(t + ATTENTE, *derniere + ECART));
        if (!m_tic->isActive())
            m_tic->start();
    }

    void annoncer()
    {
        const qint64 t = m_horloge.elapsed();
        QSet<QString> prets;
        m_attente.removeIf([&](const auto &i) {
            if (i.value() > t)
                return false;
            prets.insert(i.key());
            return true;
        });
        if (m_attente.isEmpty())
            m_tic->stop();
        if (prets.isEmpty())
            return;
        // Un dossier suivi a pu être supprimé, recréé ou remplacé par un autre :
        // la surveillance, qui visait l'ancien, est alors à refaire.
        QStringList debuts;
        for (const QString &c : std::as_const(prets))
            debuts << c + QLatin1Char('/');
        const QStringList liste = m_qt ? m_qt->directories() : QStringList();
        const QSet<QString> reels(liste.begin(), liste.end());
        for (const QString &c : std::as_const(m_voulus)) {
            if (!prets.contains(c) && std::none_of(debuts.cbegin(), debuts.cend(), [&](const QString &d) { return c.startsWith(d); }))
                continue;
            const auto pose = m_poses.constFind(c);
            if (pose != m_poses.constEnd()) {
                if (reels.contains(c) && Repere::de(c).memeDossier(*pose))
                    continue;
                retirer(c);
            }
            if (poser(c))
                prets.insert(c);
        }
        for (const QString &c : std::as_const(prets))
            m_annonces.insert(c, t);
        QMetaObject::invokeMethod(m_veilleur, [v = m_veilleur, l = QStringList(prets.begin(), prets.end())] { emit v->change(l); }, Qt::QueuedConnection);
    }

    Veilleur *m_veilleur;
    QTimer *m_tic;
    QFileSystemWatcher *m_qt = nullptr;
    QElapsedTimer m_horloge;
    QHash<quintptr, Abonne> m_abonnes;
    QSet<QString> m_voulus;
    QHash<QString, Repere> m_poses;    // réellement surveillés
    QHash<QString, qint64> m_attente;  // échéance de l'annonce
    QHash<QString, qint64> m_annonces; // dernière annonce
    QDeadlineTimer m_refus;
    int m_plafond = PLAFOND;
};

Veilleur &Veilleur::instance()
{
    static auto *v = [] {
        // Avant que Qt ne défasse l'application : un fil encore au travail la ferait planter.
        qAddPostRoutine([] { instance().arreter(); });
        return new Veilleur(QCoreApplication::instance());
    }();
    return *v;
}

Veilleur::Veilleur(QObject *parent) : QObject(parent), m_guet(new Guet(this))
{
    m_guet->moveToThread(&m_fil);
    connect(&m_fil, &QThread::finished, m_guet, &QObject::deleteLater);
    m_fil.start(QThread::LowPriority);
}

Veilleur::~Veilleur() { arreter(); }

void Veilleur::arreter()
{
    m_guet = nullptr; // détruit par la fin du fil
    m_fil.quit();
    m_fil.wait();
}

void Veilleur::suivre(const QObject *abonne, const QVector<Repere> &principaux, const QVector<Repere> &autres)
{
    if (!m_guet)
        return;
    QMetaObject::invokeMethod(m_guet, [g = m_guet, a = quintptr(abonne), principaux, autres] { g->suivre(a, principaux, autres); }, Qt::QueuedConnection);
}

QStringList Veilleur::suivis() const
{
    QStringList r;
    QMetaObject::invokeMethod(m_guet, [&] { r = m_guet->suivis(); }, Qt::BlockingQueuedConnection);
    r.sort();
    return r;
}

void Veilleur::definirPlafond(int nombre)
{
    QMetaObject::invokeMethod(m_guet, [g = m_guet, nombre] { g->definirPlafond(nombre); }, Qt::BlockingQueuedConnection);
}
