#include "Lecture.h"
#include "Fichier.h"
#include <QDateTime>
#include <QFileInfo>
#include <QJsonObject>
#include <algorithm>

namespace {
constexpr int MAX_ENTREES = 3000;

const QString FICHIER = QStringLiteral("lecture.json");
const QString FICHIER_HISTORIQUE = QStringLiteral("historique.json"); // quand il a été effacé
const QString FICHIER_MD = QStringLiteral("markdown.json"); // à part : « PDF récents » vient du premier

QString cle(const QString &pdf)
{
    const QFileInfo f(pdf);
    const QString c = f.canonicalFilePath();
    return c.isEmpty() ? f.absoluteFilePath() : c;
}

QString date(const QDateTime &vu) { return (vu.isValid() ? vu : QDateTime::currentDateTime()).toString(Qt::ISODateWithMs); }
QDateTime vu(const QJsonValue &entree) { return QDateTime::fromString(entree[u"vu"].toString(), Qt::ISODateWithMs); }

// Remplace une entrée moins récente, et oublie les plus anciennes s'il y en a trop.
void remplacer(const QString &fichier, const QString &chemin, const QJsonObject &entree)
{
    Reglages::modifier(fichier, [&](QJsonObject &tout) {
        const QString c = cle(chemin);
        const QDateTime la = vu(tout[c]);
        // Une date à venir vient d'une horloge déréglée : elle ne compte pas.
        if (la.isValid() && la > vu(entree) && la < QDateTime::currentDateTime().addSecs(60))
            return;
        tout[c] = entree;
        while (tout.size() > MAX_ENTREES) {
            auto ancien = tout.begin();
            for (auto i = tout.begin(); i != tout.end(); ++i)
                if (i.value()[u"vu"].toString() < ancien.value()[u"vu"].toString())
                    ancien = i;
            tout.erase(ancien);
        }
    });
}
} // namespace

PositionLecture Lecture::depuisJson(const QJsonObject &o)
{
    PositionLecture p;
    p.page = std::max(0, o[u"page"].toInt());
    p.decalage = std::clamp(o[u"decalage"].toDouble(), -1.0, 1.0);
    p.mode = o[u"mode"].toString(p.mode);
    p.zoom = std::clamp(o[u"zoom"].toDouble(1), 0.1, 8.0);
    p.deuxPages = o[u"deuxPages"].toBool(false);
    p.impaireGauche = o[u"impaireGauche"].toBool(false);
    p.continu = o[u"continu"].toBool(true);
    p.rotation = o[u"rotation"].toInt() & 3;
    p.vu = vu(o);
    p.pages = std::max(0, o[u"pages"].toInt());
    return p;
}

QJsonObject Lecture::versJson(const PositionLecture &p)
{
    return {{"page", p.page},
            {"decalage", p.decalage},
            {"mode", p.mode},
            {"zoom", p.zoom},
            {"deuxPages", p.deuxPages},
            {"impaireGauche", p.impaireGauche},
            {"continu", p.continu},
            {"rotation", p.rotation},
            {"pages", p.pages},
            {"vu", date(p.vu)}};
}

PositionMd Lecture::mdDepuisJson(const QJsonObject &o)
{
    PositionMd p;
    p.texte = std::max(0, o[u"texte"].toInt());
    p.decalage = o[u"decalage"].toDouble();
    p.debut = o[u"debut"].toString();
    p.zoom = o[u"zoom"].toDouble();
    p.sommaire = o[u"sommaire"].toBool(true);
    p.appels = o[u"appels"].toObject();
    p.vu = vu(o);
    return p;
}

QJsonObject Lecture::versJson(const PositionMd &p)
{
    return {{"texte", p.texte}, {"decalage", p.decalage}, {"debut", p.debut}, {"zoom", p.zoom},
            {"sommaire", p.sommaire}, {"appels", p.appels}, {"vu", date(p.vu)}};
}

bool Lecture::lire(const QString &pdf, PositionLecture &p)
{
    const QJsonObject o = Reglages::lire(FICHIER).value(cle(pdf)).toObject();
    if (o.isEmpty())
        return false;
    p = depuisJson(o);
    return true;
}

void Lecture::ecrire(const QString &pdf, const PositionLecture &p) { remplacer(FICHIER, pdf, versJson(p)); }

bool Lecture::lireMd(const QString &markdown, PositionMd &p)
{
    const QJsonObject o = Reglages::lire(FICHIER_MD).value(cle(markdown)).toObject();
    if (o.isEmpty())
        return false;
    p = mdDepuisJson(o);
    return true;
}

void Lecture::ecrireMd(const QString &markdown, const PositionMd &p) { remplacer(FICHIER_MD, markdown, versJson(p)); }

QVector<std::pair<QString, QDateTime>> Lecture::recents()
{
    QVector<std::pair<QString, QDateTime>> r;
    const QJsonObject tout = Reglages::lire(FICHIER);
    const QDateTime depuis = QDateTime::fromString(Reglages::lire(FICHIER_HISTORIQUE)[u"efface"].toString(), Qt::ISODateWithMs);
    for (auto i = tout.begin(); i != tout.end(); ++i)
        if (const QDateTime quand = vu(i.value()); !depuis.isValid() || quand > depuis)
            r.append({i.key(), quand});
    std::stable_sort(r.begin(), r.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    return r;
}

QHash<QString, std::pair<int, int>> Lecture::avancements()
{
    QHash<QString, std::pair<int, int>> r;
    const QJsonObject tout = Reglages::lire(FICHIER);
    for (auto i = tout.begin(); i != tout.end(); ++i) {
        const PositionLecture p = depuisJson(i.value().toObject());
        r.insert(i.key(), {p.page, p.pages});
    }
    return r;
}

void Lecture::effacer(bool positions)
{
    Reglages::modifier(FICHIER_HISTORIQUE, [](QJsonObject &o) { o[u"efface"] = date({}); });
    if (positions)
        for (const QString &fichier : {FICHIER, FICHIER_MD})
            Reglages::modifier(fichier, [](QJsonObject &tout) { tout = {}; });
}

void Lecture::deplacer(const QString &ancien, const QString &nouveau)
{
    const QString avant = ancien + u'/', apres = nouveau + u'/';
    for (const QString &fichier : {FICHIER, FICHIER_MD})
        Reglages::modifier(fichier, [&](QJsonObject &tout) {
            for (const QString &c : tout.keys())
                if (c.startsWith(avant) && !tout.contains(apres + c.mid(avant.size())))
                    tout.insert(apres + c.mid(avant.size()), tout.value(c));
        });
}
