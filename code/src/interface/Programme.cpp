#include "Programme.h"
#include "Fenetre.h"
#include "reglages/Fichier.h"
#include <QDir>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QThread>
#include <xcb/xcb.h>

namespace {
constexpr int MAX_DEMANDE = 1 << 20;

QString prise() { return Reglages::dossier() + QStringLiteral("/instance"); }

// Donné par le bureau à chaque lancement : autorise à passer au premier plan.
QString jetonDuBureau()
{
    const QString w = qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
    return w.isEmpty() ? qEnvironmentVariable("DESKTOP_STARTUP_ID") : w;
}

// Sous X11, le bureau laisse derrière une fenêtre qui veut passer devant toute
// seule. Ici, c'est l'utilisateur qui l'a demandé, par un second lancement.
void passerDevant(const Fenetre *f)
{
    const auto *x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    xcb_connection_t *c = x11 && QGuiApplication::platformName() == u"xcb" ? x11->connection() : nullptr;
    if (!c)
        return;
    static const char NOM[] = "_NET_ACTIVE_WINDOW";
    xcb_intern_atom_reply_t *a = xcb_intern_atom_reply(c, xcb_intern_atom(c, 0, sizeof NOM - 1, NOM), nullptr);
    if (!a)
        return;
    xcb_client_message_event_t e{};
    e.response_type = XCB_CLIENT_MESSAGE;
    e.format = 32;
    e.window = xcb_window_t(f->winId());
    e.type = a->atom;
    e.data.data32[0] = 2; // demande directe de l'utilisateur
    e.data.data32[1] = XCB_CURRENT_TIME;
    free(a);
    xcb_send_event(c, 0, xcb_setup_roots_iterator(xcb_get_setup(c)).data->root,
                   XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY, reinterpret_cast<const char *>(&e));
    xcb_flush(c);
}
} // namespace

Programme::Programme(QObject *parent) : QObject(parent) {}

Programme::~Programme() { delete m_verrou; }

bool Programme::transmettre(const QStringList &fichiers)
{
    QDir().mkpath(Reglages::dossier());
    m_verrou = new QLockFile(prise() + QStringLiteral(".lock"));
    m_verrou->setStaleLockTime(0); // périmé seulement si son programme n'existe plus
    const QByteArray demande = QJsonDocument(QJsonObject{{"fichiers", QJsonArray::fromStringList(fichiers)}, {"jeton", jetonDuBureau()}})
                                   .toJson(QJsonDocument::Compact) + '\n';
    for (int essai = 0; essai < 20; ++essai) {
        if (m_verrou->tryLock(0)) {
            ecouter();
            return false;
        }
        QLocalSocket s;
        s.connectToServer(prise());
        if (s.waitForConnected(500)) {
            s.write(demande);
            s.waitForBytesWritten(1000);
            if (s.waitForReadyRead(5000) && s.readAll().startsWith("ok"))
                return true;
            if (s.state() == QLocalSocket::ConnectedState)
                return false; // l'autre est bloqué : mieux vaut s'ouvrir à part que rien
            // Sinon il vient de se terminer : on prend sa place.
        }
        QThread::msleep(100); // l'autre est en train de démarrer
    }
    return false;
}

void Programme::ecouter()
{
    QLocalServer::removeServer(prise()); // reste d'un arrêt brutal ; nous avons le verrou
    m_serveur = new QLocalServer(this);
    m_serveur->setSocketOptions(QLocalServer::UserAccessOption);
    connect(m_serveur, &QLocalServer::newConnection, this, [this] {
        while (auto *s = m_serveur->nextPendingConnection()) {
            connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
            const auto lire = [s] {
                if (s->bytesAvailable() > MAX_DEMANDE)
                    return s->abort();
                if (!s->canReadLine())
                    return;
                const QJsonObject o = QJsonDocument::fromJson(s->readLine()).object();
                s->write("ok\n");
                s->flush();
                s->disconnectFromServer();
                QStringList l;
                for (const auto &f : o[u"fichiers"].toArray())
                    l << f.toString();
                if (const QByteArray j = o[u"jeton"].toString().toUtf8(); !j.isEmpty())
                    qputenv("XDG_ACTIVATION_TOKEN", j); // lu par Qt sous Wayland
                passerDevant(ouvrir(l));
            };
            connect(s, &QLocalSocket::readyRead, s, lire);
            if (s->bytesAvailable())
                lire();
        }
    });
    m_serveur->listen(prise());
}

Fenetre *Programme::ouvrir(const QStringList &fichiers)
{
    if (fichiers.isEmpty())
        return Fenetre::montrerAccueil();
    Fenetre *f = nullptr;
    for (const QString &c : fichiers) {
        Fenetre *la = Fenetre::avecFichier(c); // déjà ouvert quelque part ?
        if (!la)
            la = Fenetre::sansCoffre();
        la->retrouver(c);
        f = la;
    }
    f->mettreDevant();
    return f;
}
