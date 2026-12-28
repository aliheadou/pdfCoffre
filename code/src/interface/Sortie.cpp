#include "Sortie.h"
#include "pdf/PdfExtrait.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QPageRanges>
#include <QPrintEngine>
#include <QPrinter>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include <filesystem>

namespace {
QString tr(const char *texte) { return QCoreApplication::translate("Sortie", texte); }

QString ecrire(const QString &cible, QIODevice &source)
{
    QSaveFile f(cible);
    f.setDirectWriteFallback(true); // dossier où l'on ne peut pas créer d'autre fichier
    if (!f.open(QIODevice::WriteOnly))
        return tr("Impossible d'écrire à cet endroit :\n%1\n\n%2").arg(cible, f.errorString());
    QByteArray bloc(1 << 20, Qt::Uninitialized);
    for (qint64 n; (n = source.read(bloc.data(), bloc.size())) != 0;)
        if (n < 0 || f.write(bloc.constData(), n) != n) {
            const QString raison = n < 0 ? source.errorString() : f.errorString();
            f.cancelWriting();
            return tr("La copie a échoué :\n%1").arg(raison);
        }
    return f.commit() ? QString() : tr("La copie a échoué :\n%1").arg(f.errorString());
}

// « nom=valeur » comme lp l'attend : entre guillemets s'il y a des espaces.
QString option(const QString &nom, QString valeur)
{
    if (std::any_of(valeur.begin(), valeur.end(), [](QChar c) { return c.isSpace() || c == u'"' || c == u'\'' || c == u'\\'; }))
        valeur = u'"' + valeur.replace(u'\\', QStringLiteral("\\\\")).replace(u'"', QStringLiteral("\\\"")) + u'"';
    return nom + u'=' + valeur;
}

// Réglages propres à CUPS, choisis dans la boîte « Imprimer » : noms et valeurs, à la suite.
constexpr auto REGLAGES_CUPS = QPrintEngine::PrintEnginePropertyKey(0xfe00);
} // namespace

bool Sortie::memeFichier(const QString &a, const QString &b)
{
    std::error_code e;
    return std::filesystem::equivalent(a.toStdU16String(), b.toStdU16String(), e) && !e;
}

QString Sortie::copier(const QString &source, const QString &cible)
{
    QFile f(source);
    if (!f.open(QIODevice::ReadOnly))
        return tr("Ce fichier ne peut pas être lu :\n%1").arg(source);
    return ecrire(cible, f);
}

std::optional<QVector<int>> Sortie::pagesChoisies(const QPrinter &p, int nbPages, int courante)
{
    if (p.printRange() == QPrinter::CurrentPage)
        return QVector<int>{courante};
    QPageRanges choix = p.pageRanges();
    if (choix.isEmpty() && p.printRange() == QPrinter::PageRange && p.fromPage() > 0)
        choix.addRange(p.fromPage(), std::max(p.fromPage(), p.toPage()));
    if (choix.isEmpty())
        return QVector<int>();
    QVector<int> r;
    for (int i = 0; i < nbPages; ++i)
        if (choix.contains(i + 1))
            r << i;
    if (r.isEmpty())
        return {};
    return r.size() == nbPages ? QVector<int>() : r;
}

void Sortie::retirerPages(QPrinter &p)
{
    QStringList l = p.printEngine()->property(REGLAGES_CUPS).toStringList();
    if (const qsizetype i = l.indexOf(QStringLiteral("page-ranges")); i >= 0) {
        l.remove(i, std::min<qsizetype>(2, l.size() - i));
        p.printEngine()->setProperty(REGLAGES_CUPS, l);
    }
}

Sortie::Impression Sortie::preparer(const QPrinter &p, const QString &chemin, const QString &motDePasse, const QVector<int> &pages, int nbPages)
{
    Impression i{chemin, motDePasse, pages, {}, {}};
    if (!p.outputFileName().isEmpty()) {
        i.cible = p.outputFileName();
        if (p.pageOrder() == QPrinter::LastPageFirst) {
            if (pages.isEmpty())
                for (int n = 0; n < nbPages; ++n)
                    i.pages << n;
            std::reverse(i.pages.begin(), i.pages.end());
        }
        return i;
    }
    const bool paysage = p.pageLayout().orientation() == QPageLayout::Landscape;
    QStringList o{option(QStringLiteral("media"), p.pageLayout().pageSize().key())};
    switch (p.duplex()) {
    case QPrinter::DuplexNone: o << QStringLiteral("sides=one-sided"); break;
    case QPrinter::DuplexAuto: o << (paysage ? QStringLiteral("sides=two-sided-short-edge") : QStringLiteral("sides=two-sided-long-edge")); break;
    case QPrinter::DuplexLongSide: o << QStringLiteral("sides=two-sided-long-edge"); break;
    case QPrinter::DuplexShortSide: o << QStringLiteral("sides=two-sided-short-edge"); break;
    }
    if (p.copyCount() > 1 && p.collateCopies())
        o << QStringLiteral("Collate=True");
    if (p.pageOrder() == QPrinter::LastPageFirst)
        o << QStringLiteral("outputorder=reverse");
    if (p.colorMode() == QPrinter::GrayScale)
        o << QStringLiteral("print-color-mode=monochrome");
    const QStringList propres = p.printEngine()->property(REGLAGES_CUPS).toStringList();
    for (qsizetype n = 0; n + 1 < propres.size(); n += 2)
        if (!propres[n + 1].isEmpty() && propres[n] != u"page-ranges") // les pages sont déjà choisies
            o << option(propres[n], propres[n + 1]);
    i.arguments = {QStringLiteral("-d"), p.printerName(), QStringLiteral("-t"), p.docName(), QStringLiteral("-n"), QString::number(std::max(1, p.copyCount()))};
    for (const QString &x : std::as_const(o))
        i.arguments << QStringLiteral("-o") << x;
    return i;
}

QString Sortie::imprimer(const Impression &i)
{
    // Le fichier lui-même, sauf s'il faut en retirer des pages ou le déchiffrer.
    std::optional<QByteArray> extrait;
    if (!i.pages.isEmpty() || PdfExtrait::protege(i.chemin)) {
        extrait = PdfExtrait::extraire(i.chemin, i.motDePasse, i.pages);
        if (!extrait && !(i.pages.isEmpty() && i.motDePasse.isEmpty())) // sinon, CUPS saura peut-être le lire
            return tr("Les pages de ce fichier n'ont pas pu être lues :\n%1").arg(i.chemin);
    }
    if (!i.cible.isEmpty()) {
        if (!extrait)
            return copier(i.chemin, i.cible);
        QBuffer b(&*extrait);
        b.open(QIODevice::ReadOnly);
        return ecrire(i.cible, b);
    }
    const QString lp = QStandardPaths::findExecutable(QStringLiteral("lp"));
    if (lp.isEmpty())
        return tr("La commande « lp » est introuvable. Elle se trouve dans le paquet cups-client.");
    QProcess p;
    p.start(lp, extrait ? i.arguments : i.arguments + QStringList{i.chemin});
    if (extrait)
        p.write(*extrait);
    p.closeWriteChannel();
    if (!p.waitForFinished(60000))
        return tr("L'imprimante n'a pas répondu.");
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0)
        return tr("L'impression a été refusée :\n%1").arg(QString::fromLocal8Bit(p.readAllStandardError()).trimmed());
    return {};
}
