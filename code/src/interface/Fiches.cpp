#include "Fiches.h"
#include "pdf/Vignettes.h"
#include "reglages/Lecture.h"
#include <QCoreApplication>
#include <QFileInfo>

namespace {
constexpr int GARDEES = 1500, ENSEMBLE = 2, ATTENTE_MAX = 80;

QString vraiChemin(const QString &pdf)
{
    const QFileInfo f(pdf);
    const QString c = f.canonicalFilePath();
    return c.isEmpty() ? f.absoluteFilePath() : c;
}
} // namespace

Fiches &Fiches::instance()
{
    static auto *f = new Fiches(QCoreApplication::instance());
    return *f;
}

Fiches::Fiches(QObject *parent) : QObject(parent), m_vignettes(new Vignettes(this, Vignettes::Petite)), m_gardes(GARDEES)
{
    m_lus = Lecture::avancements();
    connect(m_vignettes, &Vignettes::prete, this, [this](const QString &pdf, const QImage &image, int pages, const QString &vrai) {
        --m_enCours;
        if (Garde *g = m_gardes.object(pdf)) {
            g->demandee = false;
            g->vrai = vrai;
            if (!image.isNull()) // sinon, on garde la précédente
                g->couverture = image.height() > HAUTEUR ? image.scaledToHeight(HAUTEUR, Qt::SmoothTransformation) : image;
            if (pages > 0)
                g->pages = pages;
            emit change(pdf);
            if (std::exchange(g->encore, false))
                demander(pdf);
        }
        poursuivre();
    });
}

Fiches::Fiche Fiches::de(const QString &pdf, qint64 version)
{
    Garde *g = m_gardes.object(pdf);
    if (!g) {
        g = new Garde;
        g->version = version;
        m_gardes.insert(pdf, g);
        demander(pdf);
    } else if (version && version != g->version) {
        const bool connue = g->version != 0;
        g->version = version;
        if (connue)
            demander(pdf);
    }
    Fiche f{g->couverture, -1, g->pages};
    if (const auto lu = m_lus.constFind(g->vrai); lu != m_lus.constEnd()) {
        f.page = lu->first;
        if (f.pages <= 0)
            f.pages = lu->second;
        if (f.pages > 0)
            f.page = std::min(f.page, f.pages - 1); // raccourci depuis
    }
    return f;
}

void Fiches::demander(const QString &pdf)
{
    Garde *g = m_gardes.object(pdf);
    if (!g)
        return;
    if (g->demandee) {
        g->encore = true;
        return;
    }
    g->demandee = true;
    m_attente.append(pdf);
    // Après un long défilement : les plus anciennes ne sont plus à l'écran, et
    // seront redemandées si elles y reviennent.
    while (m_attente.size() > ATTENTE_MAX)
        m_gardes.remove(m_attente.takeFirst());
    poursuivre();
}

void Fiches::poursuivre()
{
    while (m_enCours < ENSEMBLE && !m_attente.isEmpty()) {
        ++m_enCours;
        m_vignettes->demander(m_attente.takeLast());
    }
}

void Fiches::relire(const QString &pdf) { demander(pdf); }

void Fiches::noter(const QString &pdf, int page, int pages, qint64 lu)
{
    auto vrai = m_vrais.constFind(pdf);
    if (vrai == m_vrais.constEnd())
        vrai = m_vrais.insert(pdf, vraiChemin(pdf));
    if (lu < m_quand.value(*vrai) || (!lu && m_lus.contains(*vrai)))
        return;
    m_quand[*vrai] = lu;
    auto &avant = m_lus[*vrai];
    if (avant == std::pair(page, pages))
        return;
    avant = {page, pages};
    if (Garde *g = m_gardes.object(pdf); g && pages > 0)
        g->pages = pages;
    emit change(pdf);
}

void Fiches::relirePositions()
{
    m_lus = Lecture::avancements();
    m_quand.clear();
    m_vrais.clear();
    emit change({});
}
