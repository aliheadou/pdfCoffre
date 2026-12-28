#include "Session.h"
#include "Fichier.h"
#include <algorithm>

namespace {
const QString FICHIER = QStringLiteral("session.json");

QStringList liste(const QJsonValue &v)
{
    QStringList r;
    for (const auto &x : v.toArray())
        if (x.isString())
            r << x.toString();
    return r;
}

EtatFenetre depuisJson(const QJsonObject &o)
{
    EtatFenetre e;
    e.coffre = o[u"coffre"].toString();
    e.onglets = liste(o[u"onglets"]);
    e.actif = o[u"actif"].toInt(-1);
    e.deplies = liste(o[u"deplies"]);
    e.geometrie = QByteArray::fromBase64(o[u"geometrie"].toString().toLatin1());
    e.partage = QByteArray::fromBase64(o[u"partage"].toString().toLatin1());
    e.arborescence = o[u"arborescence"].toBool(true);
    e.doubles = o[u"doubles"].toObject();
    e.sansSommaire = liste(o[u"sansSommaire"]);
    e.copies = o[u"copies"].toObject();
    e.division = o[u"division"].toArray();
    if (const auto c = o[u"cotes"].toObject(); !c.isEmpty()) {
        e.gauche = std::clamp(c[u"gauche"].toInt(), 0, int(e.onglets.size()));
        e.autre = c[u"autre"].toInt(-1);
        e.part = std::clamp(c[u"part"].toDouble(0.5), 0.1, 0.9);
    }
    return e;
}

QJsonObject versJson(const EtatFenetre &e)
{
    QJsonObject o{{"coffre", e.coffre},
                  {"onglets", QJsonArray::fromStringList(e.onglets)},
                  {"actif", e.actif},
                  {"deplies", QJsonArray::fromStringList(e.deplies)},
                  {"geometrie", QString::fromLatin1(e.geometrie.toBase64())},
                  {"partage", QString::fromLatin1(e.partage.toBase64())},
                  {"arborescence", e.arborescence},
                  {"doubles", e.doubles},
                  {"sansSommaire", QJsonArray::fromStringList(e.sansSommaire)}};
    if (!e.copies.isEmpty())
        o[u"copies"] = e.copies;
    if (!e.division.isEmpty())
        o[u"division"] = e.division;
    if (e.gauche > 0)
        o[u"cotes"] = QJsonObject{{"gauche", e.gauche}, {"autre", e.autre}, {"part", e.part}};
    return o;
}
} // namespace

QVector<EtatFenetre> Session::lire()
{
    QVector<EtatFenetre> r;
    for (const auto &v : Reglages::lire(FICHIER)[u"fenetres"].toArray())
        if (const EtatFenetre e = depuisJson(v.toObject()); !e.coffre.isEmpty() || !e.onglets.isEmpty())
            r << e;
    return r;
}

bool Session::ecrire(const QVector<EtatFenetre> &fenetres)
{
    return Reglages::modifier(FICHIER, [&](QJsonObject &o) {
        QJsonArray l;
        QJsonObject coffres = o[u"coffres"].toObject();
        for (const EtatFenetre &e : fenetres) {
            const QJsonObject x = versJson(e);
            l.append(x);
            if (!e.coffre.isEmpty())
                coffres[e.coffre] = x;
        }
        o[u"fenetres"] = l;
        o[u"coffres"] = coffres;
    });
}

std::optional<EtatFenetre> Session::coffre(const QString &id)
{
    if (const auto v = Reglages::lire(FICHIER)[u"coffres"][id]; v.isObject())
        return depuisJson(v.toObject());
    for (const EtatFenetre &e : lire()) // séance enregistrée avant que chaque coffre ait son état
        if (e.coffre == id)
            return e;
    return {};
}

void Session::oublier(const QString &coffre)
{
    Reglages::modifier(FICHIER, [&](QJsonObject &o) {
        QJsonObject coffres = o[u"coffres"].toObject();
        coffres.remove(coffre);
        o[u"coffres"] = coffres;
    });
}

void Session::oublierFenetres()
{
    Reglages::modifier(FICHIER, [](QJsonObject &o) { o[u"fenetres"] = QJsonArray(); });
}
