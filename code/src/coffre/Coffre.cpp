#include "Coffre.h"
#include "reglages/Fichier.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QUuid>
#include <algorithm>

namespace {
const QString FICHIER = QStringLiteral("coffres.json");
const QStringList TRIS{QStringLiteral("nom"), QStringLiteral("nom-inverse"), QStringLiteral("recents"), QStringLiteral("anciens")};

Coffre depuisJson(const QJsonObject &o)
{
    Coffre c;
    c.id = o[u"id"].toString();
    c.nom = o[u"nom"].toString();
    for (const auto &d : o[u"dossiers"].toArray())
        c.dossiers << d.toString();
    c.tri = Coffre::Tri(std::max(0, int(TRIS.indexOf(o[u"tri"].toString()))));
    c.toutAfficher = o[u"toutAfficher"].toBool();
    c.ouvert = QDateTime::fromString(o[u"ouvert"].toString(), Qt::ISODateWithMs);
    return c;
}

QJsonObject versJson(const Coffre &c)
{
    return {{"id", c.id},
            {"nom", c.nom},
            {"dossiers", QJsonArray::fromStringList(c.dossiers)},
            {"tri", TRIS[c.tri]},
            {"toutAfficher", c.toutAfficher},
            {"ouvert", c.ouvert.toString(Qt::ISODateWithMs)}};
}

QString reel(const QString &d)
{
    const QString c = QFileInfo(d).canonicalFilePath();
    return c.isEmpty() ? QDir::cleanPath(d) : c;
}
} // namespace

QVector<Coffre> Coffres::lister()
{
    QVector<Coffre> r;
    for (const auto &v : Reglages::lire(FICHIER)[u"coffres"].toArray())
        r << depuisJson(v.toObject());
    std::stable_sort(r.begin(), r.end(), [](const Coffre &a, const Coffre &b) { return a.ouvert > b.ouvert; });
    return r;
}

std::optional<Coffre> Coffres::trouver(const QString &id)
{
    for (const Coffre &c : lister())
        if (c.id == id)
            return c;
    return {};
}

bool Coffres::enregistrer(Coffre &c)
{
    if (c.id.isEmpty())
        c.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    return Reglages::modifier(FICHIER, [&](QJsonObject &o) {
        QJsonArray l = o[u"coffres"].toArray();
        auto i = std::find_if(l.begin(), l.end(), [&](const auto &v) { return v.toObject()[u"id"].toString() == c.id; });
        if (i != l.end())
            *i = versJson(c);
        else
            l.append(versJson(c));
        o[u"coffres"] = l;
    });
}

bool Coffres::retirer(const QString &id)
{
    return Reglages::modifier(FICHIER, [&](QJsonObject &o) {
        QJsonArray reste;
        for (const auto &v : o[u"coffres"].toArray())
            if (v.toObject()[u"id"].toString() != id)
                reste.append(v);
        o[u"coffres"] = reste;
    });
}

QStringList Coffres::nomsDistincts(const QStringList &dossiers)
{
    // Ajoute des dossiers parents jusqu'à ce que chaque nom soit unique.
    const auto suffixe = [](const QString &d, int n) {
        const QStringList m = QDir::cleanPath(d).split(u'/', Qt::SkipEmptyParts);
        return m.isEmpty() ? QStringLiteral("/") : m.mid(std::max(0, int(m.size()) - n)).join(u'/');
    };
    QStringList r;
    for (const QString &d : dossiers) {
        const QString nom = suffixe(d, 1);
        const int profondeur = int(d.count(u'/')) + 1;
        int n = 1;
        const auto ambigu = [&] {
            return std::any_of(dossiers.begin(), dossiers.end(), [&](const QString &x) { return x != d && suffixe(x, n) == suffixe(d, n); });
        };
        while (n < profondeur && ambigu())
            ++n;
        const QString s = suffixe(d, n);
        r << (n == 1 ? nom : QStringLiteral("%1 (%2)").arg(nom, s.left(s.size() - nom.size() - 1)));
    }
    return r;
}

QStringList Coffres::chevauchements(const QStringList &dossiers)
{
    QStringList r;
    for (const QString &a : dossiers)
        for (const QString &b : dossiers)
            if (reel(a) != reel(b) && reel(b).startsWith(reel(a) == u"/" ? QStringLiteral("/") : reel(a) + u'/'))
                r << QCoreApplication::translate("Coffres", "« %1 » est déjà compris dans « %2 ».").arg(b, a);
    return r;
}

bool Coffres::memeDossier(const QString &a, const QString &b) { return reel(a) == reel(b); }
