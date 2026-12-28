#include "Fichier.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>

QString Reglages::dossier()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/pdfCoffre");
}

static QJsonObject charger(const QString &chemin, bool *abime)
{
    QFile f(chemin);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray texte = f.readAll();
    QJsonParseError e;
    const QJsonDocument d = QJsonDocument::fromJson(texte, &e);
    if (abime)
        *abime = !texte.trimmed().isEmpty() && (e.error != QJsonParseError::NoError || !d.isObject());
    return d.object();
}

QJsonObject Reglages::lire(const QString &nom) { return charger(dossier() + u'/' + nom, nullptr); }

bool Reglages::modifier(const QString &nom, const std::function<void(QJsonObject &)> &changement)
{
    if (!QDir().mkpath(dossier()))
        return false;
    const QString chemin = dossier() + u'/' + nom;
    QLockFile verrou(chemin + QStringLiteral(".lock"));
    if (!verrou.tryLock(2000))
        return false;
    bool abime = false;
    QJsonObject o = charger(chemin, &abime);
    if (abime) { // on garde une copie avant de repartir de zéro
        QFile::remove(chemin + QStringLiteral(".abime"));
        QFile::copy(chemin, chemin + QStringLiteral(".abime"));
    }
    changement(o);
    QSaveFile f(chemin);
    return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(o).toJson()) >= 0 && f.commit();
}
