#include "Equation.h"
#include "atom/atom.h"
#include "box/box_group.h"
#include "box/box_single.h"
#include "core/core.h"
#include "core/formula.h"
#include "core/macro.h"
#include "fonts/fonts.h"
#include "qt/graphic_qt.h"
#include <QCache>
#include <QColor>
#include <cmath>

// Mesures pour une taille de 1 pixel : la même forme sert à tous les zooms.
struct Equation::Forme {
    tex::sptr<tex::Box> boite; // nulle si l'équation n'est pas reconnue
};

// Les polices, rangées dans la bibliothèque ; la macro de Qt veut être hors de tout espace de noms.
static void chargerPolices() { Q_INIT_RESOURCE(latex); }

namespace {
// Au-delà, une équation pourrait bloquer l'application.
constexpr qsizetype MAX_CODE = 4000;
constexpr int MAX_NIVEAUX = 60;
constexpr long MAX_TRAVAIL = 100000; // éléments et boîtes
constexpr double MAX_COTE = 400;     // en hauteurs de lettre
constexpr float TAILLE = 16;         // pour les mesures en pixels ou en points d'une équation

void preparer()
{
    static const bool fait = [] {
        chargerPolices();
        tex::NewCommandMacro::_init_();
        tex::DefaultTeXFont::_init_();
        tex::Formula::_init_();
        tex::TextRenderingBox::_init_();
        return true;
    }();
    Q_UNUSED(fait)
}

// Accolades bien fermées, pas trop d'imbrications, et rien d'inachevé à la fin.
bool accoladesEnOrdre(const QString &s)
{
    int niveau = 0;
    for (qsizetype i = 0; i < s.size(); ++i) {
        if (s[i] == u'\\') { // le caractère suivant ne compte pas
            if (++i == s.size())
                return false;
        } else if (s[i] == u'{' && ++niveau > MAX_NIVEAUX) {
            return false;
        } else if (s[i] == u'}' && --niveau < 0) {
            return false;
        }
    }
    return niveau == 0;
}

tex::sptr<tex::Box> composer(const QString &code, bool centree, double largeurMax)
{
    if (code.size() > MAX_CODE || !accoladesEnOrdre(code))
        return {};
    try {
        preparer();
        tex::Budget::reset(MAX_TRAVAIL);
        tex::Formula f;
        tex::TeXParser(false, code.toStdWString(), &f).parse();
        if (!f._root)
            return {};
        tex::Environment e(centree ? tex::TexStyle::display : tex::TexStyle::text, tex::sptrOf<tex::DefaultTeXFont>(TAILLE));
        auto b = f._root->createBox(e);
        if (largeurMax > 0)
            b = tex::BoxSplitter::split(b, float(largeurMax), 0.5f);
        for (const float x : {b->_width, b->_height, b->_depth})
            if (!std::isfinite(x) || std::abs(x) > MAX_COTE)
                return {};
        return b->_width > 0 ? b : nullptr;
    } catch (const std::exception &) {
        return {};
    }
}
} // namespace

std::shared_ptr<const Equation> Equation::lire(const QString &code, bool centree, double taille, double largeurMax)
{
    static auto &faites = *new QCache<QString, std::shared_ptr<const Forme>>(2000);
    const auto forme = [&](double limite) {
        const QString cle = QStringLiteral("%1 %2 ").arg(int(centree)).arg(limite) + code;
        if (const auto *deja = faites.object(cle))
            return *deja;
        const auto f = std::make_shared<const Forme>(Forme{composer(code, centree, limite)});
        faites.insert(cle, new std::shared_ptr<const Forme>(f));
        return f;
    };
    const auto r = std::make_shared<Equation>();
    r->m_forme = forme(0);
    r->m_taille = taille;
    if (r->m_forme->boite && largeurMax > 0 && r->largeur() > largeurMax) {
        if (const auto coupee = forme(largeurMax / taille); coupee->boite)
            r->m_forme = coupee;
        r->m_taille = std::min(taille, largeurMax / r->m_forme->boite->_width);
    }
    return r->m_forme->boite ? r : nullptr;
}

double Equation::largeur() const { return m_forme->boite->_width * m_taille; }
double Equation::hauteur() const { return m_forme->boite->_height * m_taille; }
double Equation::profondeur() const { return m_forme->boite->_depth * m_taille; }

void Equation::dessiner(QPainter *g, const QPointF &depart, const QColor &couleur) const
{
    g->save();
    g->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    g->translate(depart);
    g->scale(m_taille, m_taille);
    tex::Graphics2D_qt d(g, couleur.rgba());
    m_forme->boite->draw(d, 0, 0);
    g->restore();
}
