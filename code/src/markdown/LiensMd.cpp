#include "LiensMd.h"
#include "DocumentMd.h"
#include "coffre/Coffre.h"
#include "coffre/Explorateur.h"
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>

using namespace Markdown;

Cible Markdown::analyser(const QString &lien, bool wiki)
{
    Cible c;
    QString s = lien.trimmed();
    if (s.isEmpty())
        return c;
    if (estAdresse(s)) {
        c.genre = Cible::Web;
        c.texte = s;
        return c;
    }
    const auto decoder = [wiki](const QString &t) { return wiki ? t : QUrl::fromPercentEncoding(t.toUtf8()); };
    if (s.startsWith(u'#')) {
        c.genre = Cible::Ici;
        c.texte = decoder(s.mid(1));
        return c;
    }
    static const QRegularExpression schema(QStringLiteral("^([a-zA-Z][a-zA-Z0-9+.-]+):(?=\\S)"));
    if (const auto m = schema.match(s); m.hasMatch() && !wiki) {
        if (m.captured(1).compare(u"file", Qt::CaseInsensitive) != 0)
            return c; // obsidian:, javascript:…
        s = s.mid(5);
        if (s.startsWith(u"//localhost/"))
            s = s.mid(11);
        else if (s.startsWith(u"//"))
            s = s.mid(2);
    }
    const auto essayer = [&](const QString &fichier, const QString &ancre) {
        c.essais.append({decoder(fichier), decoder(ancre)});
        if (decoder(fichier) != fichier)
            c.essais.append({fichier, decoder(ancre)});
    };
    essayer(s, {});
    for (qsizetype i = s.lastIndexOf(u'#'); i > 0; i = s.lastIndexOf(u'#', i - 1))
        essayer(s.left(i), s.mid(i + 1));
    c.genre = Cible::Fichier;
    return c;
}

int Markdown::pageDe(const QString &ancre)
{
    for (const QString &m : ancre.split(u'&'))
        if (m.startsWith(u"page=", Qt::CaseInsensitive))
            if (const int p = m.mid(5).trimmed().toInt(); p > 0)
                return p - 1;
    return -1;
}

namespace {
// Le fichier écrit, ou le markdown de ce nom.
QString existant(const QString &chemin)
{
    for (const QString &c : {chemin, chemin + QStringLiteral(".md")})
        if (const QFileInfo f(c); f.isFile())
            return QDir::cleanPath(f.absoluteFilePath());
    return {};
}

QStringList dossiersAuDessus(const QString &origine, const QStringList &coffre)
{
    QStringList r;
    const QString maison = QDir::homePath();
    for (QString d = QFileInfo(origine).absolutePath();; d = QFileInfo(d).path()) {
        r << d;
        const bool limite = std::any_of(coffre.begin(), coffre.end(), [&](const QString &x) { return Coffres::memeDossier(x, d); });
        if (limite || d == maison || d == u"/")
            return r;
    }
}
} // namespace

QVector<Trouvaille> Markdown::trouver(const QVector<Cible> &cibles, const QString &origine, const QStringList &coffre, const std::atomic_bool &stop)
{
    QVector<Trouvaille> r(cibles.size());
    const QStringList dossiers = dossiersAuDessus(origine, coffre);
    QSet<QString> noms; // à chercher partout
    const auto dernier = [](const QString &f) { return Explorateur::nomSimple(f.section(u'/', -1)); };
    for (qsizetype i = 0; i < cibles.size(); ++i) {
        for (const Cible::Essai &e : cibles[i].essais) {
            if (e.fichier.startsWith(u'/')) { // depuis la racine du disque, ou celle du coffre
                QStringList l{existant(e.fichier)};
                for (const QString &d : coffre + dossiers)
                    l << existant(d + e.fichier);
                l.removeAll(QString());
                if (!l.isEmpty())
                    r[i].fichiers << l.first();
            } else {
                for (const QString &d : dossiers)
                    if (const QString f = existant(d + u'/' + e.fichier); !f.isEmpty()) {
                        r[i].fichiers << f;
                        break;
                    }
            }
            if (!r[i].fichiers.isEmpty()) {
                r[i].ancre = e.ancre;
                break;
            }
        }
        if (r[i].fichiers.isEmpty())
            for (const Cible::Essai &e : cibles[i].essais)
                if (const QString n = dernier(e.fichier); !n.isEmpty())
                    noms << n << n + QStringLiteral(".md");
    }
    if (noms.isEmpty() || coffre.isEmpty())
        return r;

    const QHash<QString, QStringList> partout = Explorateur::reperer(coffre, noms, stop);
    for (qsizetype i = 0; i < cibles.size(); ++i) {
        for (const Cible::Essai &e : cibles[i].essais) {
            if (!r[i].fichiers.isEmpty())
                break;
            for (const QString &fin : {QString(), QStringLiteral(".md")}) {
                QStringList l = partout.value(dernier(e.fichier) + fin);
                // De préférence : même suite de dossiers, puis mêmes majuscules.
                const QString ecrit = QDir::cleanPath(e.fichier + fin).normalized(QString::NormalizationForm_C);
                const auto garder = [&l](auto test) {
                    QStringList mieux;
                    std::copy_if(l.begin(), l.end(), std::back_inserter(mieux), test);
                    if (!mieux.isEmpty())
                        l = mieux;
                };
                garder([&](const QString &c) { return Explorateur::nomSimple(c).endsWith(u'/' + Explorateur::nomSimple(ecrit)); });
                garder([&](const QString &c) { return c.normalized(QString::NormalizationForm_C).endsWith(u'/' + ecrit.section(u'/', -1)); });
                if (!l.isEmpty()) {
                    r[i] = {l, e.ancre};
                    break;
                }
            }
        }
    }
    return r;
}
