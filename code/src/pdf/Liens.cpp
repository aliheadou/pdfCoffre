#include "Liens.h"
#include <QDir>
#include <QFileInfo>
#include <QStringDecoder>
#include <QUrl>

namespace {
// Poppler lit certains noms comme du PDFDocEncoding alors que LaTeX les écrit
// en UTF-8 : « été » devient « Ã©tÃ© ». Rend le texte réparé, ou vide si le
// texte n'est pas dans ce cas.
QString reparerUtf8(const QString &t)
{
    static const QString hautes = QStringLiteral(
        u"\u2022\u2020\u2021\u2026\u2014\u2013\u0192\u2044\u2039\u203A\u2212\u2030\u201E\u201C\u201D\u2018"
        u"\u2019\u201A\u2122\uFB01\uFB02\u0141\u0152\u0160\u0178\u017D\u0131\u0142\u0153\u0161\u017E");
    QByteArray octets;
    bool accents = false;
    for (const QChar c : t) {
        const qsizetype i = hautes.indexOf(c);
        if (i >= 0)
            octets.append(char(0x80 + i));
        else if (c == QChar(0x20AC))
            octets.append(char(0xA0));
        else if (c.unicode() < 0x100)
            octets.append(char(c.unicode()));
        else
            return {};
        accents = accents || c.unicode() >= 0x80;
    }
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString r = utf8(octets);
    return accents && !utf8.hasError() ? r : QString();
}
} // namespace

CibleLien analyserLien(const QString &cible, const QString &pdfOrigine)
{
    CibleLien r;
    QString s = cible.trimmed();
    if (s.isEmpty())
        return r;

    const QString schema = s.section(QLatin1Char(':'), 0, 0).toLower();
    const bool aSchema = s.contains(QLatin1Char(':')) && !schema.contains(QLatin1Char('/'));
    if (aSchema && (schema == u"http" || schema == u"https" || schema == u"mailto" || schema == u"ftp")) {
        r.genre = CibleLien::Web;
        r.chemin = s;
        return r;
    }
    if (s.startsWith(u"www.")) {
        r.genre = CibleLien::Web;
        r.chemin = QStringLiteral("http://") + s;
        return r;
    }

    if (aSchema && schema == u"file") {
        s = s.mid(5);
        if (s.startsWith(u"//localhost/"))
            s = s.mid(11);
        else if (s.startsWith(u"//"))
            s = s.mid(2);
    } else if (aSchema && schema == u"run") {
        s = s.mid(4);
    }

    const QDir dossier = QFileInfo(pdfOrigine).absoluteDir();
    // Le nom peut contenir un vrai « # » ou un vrai « % » : on essaie d'abord
    // le texte tel quel, puis sans fragment, puis décodé.
    QString fragment;
    QString base = s;
    const auto existe = [&](const QString &nom) {
        const QFileInfo f(dossier.absoluteFilePath(nom));
        return f.isFile();
    };
    const QString repare = reparerUtf8(s);
    if (!repare.isEmpty() && !existe(s.section(QLatin1Char('#'), 0, 0)))
        base = s = repare;
    const auto decoder = [](const QString &t) { return QUrl::fromPercentEncoding(t.toUtf8()); };
    if (!existe(s) && !existe(decoder(s))) {
        const qsizetype i = s.lastIndexOf(QLatin1Char('#'));
        if (i >= 0) {
            base = s.left(i);
            fragment = decoder(s.mid(i + 1));
        }
    }
    if (!existe(base) && existe(decoder(base)))
        base = decoder(base);
    else if (!existe(base) && aSchema && schema == u"file")
        base = decoder(base);

    if (base.isEmpty()) // « #page=3 » seul : le document lui-même
        r.chemin = QFileInfo(pdfOrigine).absoluteFilePath();
    else
        r.chemin = QDir::cleanPath(dossier.absoluteFilePath(base));

    for (const QString &morceau : fragment.split(QLatin1Char('&'), Qt::SkipEmptyParts)) {
        bool ok = false;
        if (morceau.startsWith(u"page=")) {
            const int p = morceau.mid(5).toInt(&ok);
            if (ok && p > 0)
                r.page = p - 1;
        } else if (morceau.startsWith(u"nameddest=")) {
            r.nom = morceau.mid(10);
        } else if (!morceau.contains(QLatin1Char('='))) {
            r.nom = morceau;
        }
    }

    const QFileInfo f(r.chemin);
    if (!f.isFile())
        r.genre = CibleLien::Absent;
    else if (f.suffix().compare(u"pdf", Qt::CaseInsensitive) == 0)
        r.genre = CibleLien::Pdf;
    else
        r.genre = CibleLien::AutreFichier;
    return r;
}

QStringList commandeDjvu(const QString &application, const QString &fichier, int page)
{
    const QString n = QString::number(page + 1), a = application.toLower();
    if (a.contains(u"evince"))
        return {QStringLiteral("evince"), QStringLiteral("--page-index=") + n, fichier};
    if (a.contains(u"okular"))
        return {QStringLiteral("okular"), QStringLiteral("-p"), n, fichier};
    if (a.contains(u"zathura"))
        return {QStringLiteral("zathura"), QStringLiteral("-P"), n, fichier};
    if (a.contains(u"djview"))
        return {QStringLiteral("djview"), QStringLiteral("-page=") + n, fichier};
    return {};
}
