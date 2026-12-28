#include "Vignettes.h"
#include "PdfTravail.h"
#include "reglages/Fichier.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMutex>
#include <QSaveFile>
#include <algorithm>
#include <poppler-qt6.h>

namespace {
struct Reglage { QSize taille; int max, menage; const char *dossier; }; // ménage : toutes les n images faites
constexpr Reglage REGLAGES[]{{{300, 400}, 400, 1, "/vignettes"}, {{96, 128}, 6000, 100, "/couvertures"}};
const QString SOURCE = QStringLiteral("source"); // taille et date du PDF, dans le PNG
const QString PAGES = QStringLiteral("pages");

QMutex s_dossiers;     // écrire une image, ou les effacer toutes
int s_effacements = 0; // une image commencée avant un effacement n'est pas gardée

QString dossier(Vignettes::Format f) { return Reglages::dossier() + QLatin1String(REGLAGES[f].dossier); }
} // namespace

Vignettes::Vignettes(QObject *parent, Format format) : QObject(parent), m_format(format)
{
    PdfTravail::preparerPoppler();
    m_fils.setMaxThreadCount(2);
    m_fils.setThreadPriority(QThread::LowPriority);
}

Vignettes::~Vignettes()
{
    abandonner();
    m_fils.waitForDone();
}

void Vignettes::demander(const QString &pdf)
{
    m_fils.start([this, pdf, jeton = m_jeton] {
        const QImage i = *jeton ? QImage() : obtenir(pdf, m_format, *jeton);
        const QFileInfo f(pdf);
        const QString vrai = f.exists() ? f.canonicalFilePath() : f.absoluteFilePath();
        if (!*jeton)
            emit prete(pdf, i, i.text(PAGES).toInt(), vrai);
    });
}

void Vignettes::abandonner()
{
    *m_jeton = true;
    m_fils.clear();
    m_jeton = std::make_shared<std::atomic_bool>(false);
}

void Vignettes::effacer()
{
    QMutexLocker l(&s_dossiers);
    ++s_effacements;
    for (const Format f : {Grande, Petite})
        QDir(dossier(f)).removeRecursively();
}

QString Vignettes::fichier(const QString &pdf, Format format)
{
    const QFileInfo f(pdf);
    const QString c = f.canonicalFilePath();
    const QByteArray nom = QCryptographicHash::hash((c.isEmpty() ? f.absoluteFilePath() : c).toUtf8(), QCryptographicHash::Sha1).toHex();
    return dossier(format) + u'/' + QString::fromLatin1(nom) + QStringLiteral(".png");
}

QImage Vignettes::obtenir(const QString &pdf, Format format, std::atomic_bool &stop)
{
    const QFileInfo f(pdf);
    if (!f.isFile())
        return {};
    const QString source = QStringLiteral("%1/%2").arg(f.size()).arg(f.lastModified().toMSecsSinceEpoch());
    const QString ici = fichier(pdf, format);
    const int effacements = [] { QMutexLocker l(&s_dossiers); return s_effacements; }();
    if (const QImage gardee(ici); !gardee.isNull() && gardee.text(SOURCE) == source)
        return gardee;

    const auto doc = Poppler::Document::load(pdf);
    if (!doc || doc->isLocked() || stop)
        return {};
    doc->setRenderHint(Poppler::Document::Antialiasing);
    doc->setRenderHint(Poppler::Document::TextAntialiasing);
    doc->setPaperColor(Qt::white);
    const auto page = doc->page(0);
    const QSizeF t = page ? page->pageSizeF() : QSizeF();
    if (t.width() < 1 || t.height() < 1)
        return {};
    const QSize max = REGLAGES[format].taille;
    const double e = std::min(max.width() / t.width(), max.height() / t.height());
    QImage image = page->renderToImage(
        72 * e, 72 * e, 0, 0, std::max(1, qRound(t.width() * e)), std::max(1, qRound(t.height() * e)), Poppler::Page::Rotate0,
        [](const QImage &, const QVariant &) {}, [](const QVariant &) { return false; },
        [](const QVariant &v) { return static_cast<std::atomic_bool *>(v.value<void *>())->load(); },
        QVariant::fromValue(static_cast<void *>(&stop)));
    if (stop || image.isNull())
        return {};
    image.setText(SOURCE, source);
    image.setText(PAGES, QString::number(doc->numPages()));
    QMutexLocker l(&s_dossiers);
    if (effacements != s_effacements)
        return image;
    QDir().mkpath(dossier(format));
    QSaveFile s(ici);
    if (s.open(QIODevice::WriteOnly) && image.save(&s, "PNG"))
        s.commit();
    static std::atomic_int faites[2]{};
    if (faites[format]++ % REGLAGES[format].menage == 0)
        nettoyer(format);
    return image;
}

// Les plus anciennes sont effacées ; elles seront refaites au besoin. s_dossiers est verrouillé.
void Vignettes::nettoyer(Format format)
{
    const int garder = REGLAGES[format].max;
    const auto tout = QDir(dossier(format)).entryInfoList({QStringLiteral("*.png")}, QDir::Files, QDir::Time);
    if (tout.size() <= garder)
        return;
    for (qsizetype i = garder * 3 / 4; i < tout.size(); ++i)
        QFile::remove(tout[i].filePath());
}
