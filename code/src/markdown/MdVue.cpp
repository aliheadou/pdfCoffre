#include "MdVue.h"
#include "Equation.h"
#include "interface/Icones.h"
#include "interface/Style.h"
#include "interface/Theme.h"
#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QContextMenuEvent>
#include <QFontDatabase>
#include <QMimeData>
#include <QPageRanges>
#include <QPainter>
#include <QPointer>
#include <QPrinter>
#include <QScrollBar>
#include <QSet>
#include <QTextBlock>
#include <QTextDocumentFragment>
#include <QTextObjectInterface>
#include <QTextTable>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

using namespace Markdown;

namespace {
// Mesures de la mise en page, pour un texte de 15,5 pixels.
constexpr double TEXTE = 15.5, INTERLIGNE = 24, COLONNE = 760, COTE = 36, HAUT = 26, BAS = 60;
constexpr double LIGNE_CODE = 21, RETRAIT = 22, RETRAIT_CASE = 27, MARGE_APPEL = 14;
constexpr double ESPACE_CODE = 5; // de chaque côté, dans son fond
constexpr double EQUATION = 1.05, EQUATION_CENTREE = 1.13; // par rapport au texte
constexpr double TITRES[] = {26, 20, 17.5, 15.5, 15.5, 15.5};
constexpr char EMOJIS[] = "Noto Color Emoji"; // sinon Qt les prend, sans couleur, dans une autre police
constexpr double LIGNES[] = {32.5, 26, 24, 24, 24, 24};

enum { Objet = QTextFormat::UserObject + 1 }; // image ou équation, à la place d'un caractère
enum {
    ProprieteCode = QTextFormat::UserProperty + 1, ProprieteSource, ProprieteImage, ProprieteGauche, ProprieteDroite,
    ProprieteEquation // sa taille, si elle est reconnue
};

QColor couleurAppel(const QString &type)
{
    static const QHash<QString, int> familles{
        {"abstract", 1}, {"summary", 1}, {"tldr", 1}, {"tip", 1}, {"hint", 1}, {"important", 1}, {"success", 1}, {"check", 1}, {"done", 1},
        {"question", 2}, {"help", 2}, {"faq", 2}, {"warning", 2}, {"caution", 2}, {"attention", 2},
        {"failure", 3}, {"fail", 3}, {"missing", 3}, {"danger", 3}, {"error", 3}, {"bug", 3},
        {"example", 4}, {"quote", 5}, {"cite", 5}};
    const Couleurs &c = Theme::couleurs();
    switch (familles.value(type)) { // inconnu : comme « note »
    case 1: return c.vert;
    case 2: return c.jaune;
    case 3: return c.rouge;
    case 4: return c.violet;
    case 5: return c.doux;
    default: return c.bleu;
    }
}

// Sans accents ni majuscules, avec la place d'origine de chaque caractère.
QString plier(const QString &t, QVector<int> *places = nullptr)
{
    QString r;
    for (qsizetype i = 0; i < t.size(); ++i) {
        const int n = t[i].isHighSurrogate() && i + 1 < t.size() ? 2 : 1;
        for (const QChar c : t.mid(i, n).normalized(QString::NormalizationForm_KD).toCaseFolded())
            if (!c.isMark()) {
                r += c;
                if (places)
                    places->append(int(i));
            }
        i += n - 1;
    }
    return r;
}

// Image, équation, ou le texte qui les remplace.
class Objets : public QObject, public QTextObjectInterface
{
    Q_OBJECT
    Q_INTERFACES(QTextObjectInterface)
public:
    using QObject::QObject;
    double largeur = 100; // de la colonne
    double unite = 1;
    double echelle = 1; // des images : 1 au zoom de départ
    double hauteurMax = 0; // des images imprimées ; 0 : aucune
    QHash<QString, QImage> images;
    QHash<const QTextTable *, QVector<double>> tables; // largeurs de leurs colonnes, sans les marges

    static std::shared_ptr<const Equation> equation(const QTextFormat &f, double largeur = 0)
    {
        if (!f.hasProperty(ProprieteEquation))
            return {};
        const QString s = f.stringProperty(ProprieteSource);
        const int d = centree(f) ? 2 : 1;
        return Equation::lire(s.sliced(d, s.size() - 2 * d), d == 2, f.doubleProperty(ProprieteEquation), largeur);
    }
    static bool centree(const QTextFormat &f) { return f.stringProperty(ProprieteSource).startsWith(u"$$"); }

    // Place prise au-dessus et au-dessous de la ligne d'écriture.
    std::pair<double, double> emprise(const QTextCharFormat &f)
    {
        const double h = intrinsicSize(nullptr, 0, f).height(), x = QFontMetrics(f.font()).xHeight() / 2.0;
        return f.verticalAlignment() == QTextCharFormat::AlignMiddle ? std::pair{(h + x) / 2, (h - x) / 2} : std::pair{h, 0.0};
    }

    QSizeF intrinsicSize(QTextDocument *d, int position, const QTextFormat &f) override
    {
        if (const QImage i = images.value(f.stringProperty(ProprieteImage)); !i.isNull()) {
            QSizeF t = i.deviceIndependentSize();
            const double demandee = f.doubleProperty(QTextFormat::ImageWidth), voulue = std::min(largeur, echelle * (demandee > 0 ? demandee : t.width()));
            const double taille = voulue / t.width();
            return t * (hauteurMax > 0 ? std::min(taille, hauteurMax / t.height()) : taille);
        }
        if (const auto e = equation(f, place(d, position)))
            return {d && centree(f) ? place(d, position) : e->largeur(), hauteur(*e, f.toCharFormat())}; // centrée : elle prend toute la ligne
        // Qt pose le bas d'un objet sur la ligne : la descente des lettres dépasse au-dessous.
        const QFontMetricsF m(f.toCharFormat().font());
        const QSizeF t = m.boundingRect(QRectF(0, 0, largeur, 1e6), Qt::TextWrapAnywhere, f.stringProperty(ProprieteSource)).size();
        return {std::ceil(t.width()) + 1, t.height() - m.descent()};
    }
    void drawObject(QPainter *g, const QRectF &r, QTextDocument *d, int position, const QTextFormat &f) override
    {
        if (const QImage i = images.value(f.stringProperty(ProprieteImage)); !i.isNull()) {
            g->setRenderHint(QPainter::SmoothPixmapTransform);
            return g->drawImage(r, i);
        }
        if (const auto e = equation(f, place(d, position)))
            return e->dessiner(g, {r.center().x() - e->largeur() / 2, ecriture(*e, f.toCharFormat(), r, d->findBlock(position), position)}, f.foreground().color());
        g->setFont(f.toCharFormat().font());
        g->setPen(Theme::couleurs().doux);
        g->drawText(r, Qt::TextWrapAnywhere | Qt::TextDontClip, f.stringProperty(ProprieteSource));
    }

private:
    // Largeur disponible à cet endroit.
    double place(const QTextDocument *d, int position) const
    {
        const QTextBlock b = d ? d->findBlock(position) : QTextBlock();
        if (!b.isValid())
            return largeur;
        if (const auto *t = QTextCursor(b).currentTable(); t && tables.contains(t))
            return std::max(1.0, tables[t].value(t->cellAt(position).column(), largeur));
        return std::max(1.0, largeur - unite * (b.blockFormat().doubleProperty(ProprieteGauche) + b.blockFormat().doubleProperty(ProprieteDroite)));
    }
    // Hauteur à demander à Qt pour que la ligne ait la place de l'équation.
    double hauteur(const Equation &e, const QTextCharFormat &f) const
    {
        const double haut = e.hauteur(), bas = e.profondeur();
        if (centree(f))
            return std::max(INTERLIGNE, (haut + bas) / unite + 8) * unite;
        const QFontMetrics m(f.font());
        if (f.verticalAlignment() == QTextCharFormat::AlignMiddle) { // Qt en compte la moitié au-dessus du quart d'un x
            const double x = m.xHeight() / 2.0;
            return std::max(2 * haut - x, 2 * bas + x);
        }
        return haut + std::max(0.0, bas - m.descent()); // le reste va sous la ligne, comme les lettres
    }
    // Hauteur, dans la page, de la ligne d'écriture.
    static double ecriture(const Equation &e, const QTextCharFormat &f, const QRectF &r, const QTextBlock &b, int position)
    {
        if (centree(f))
            return r.center().y() + (e.hauteur() - e.profondeur()) / 2;
        const QTextLine l = b.layout()->lineForTextPosition(position - b.position());
        if (f.verticalAlignment() != QTextCharFormat::AlignMiddle || !l.isValid())
            return r.top() + e.hauteur();
        // Mais il dessine l'objet au milieu de la ligne.
        return r.center().y() + (l.ascent() - l.descent() - std::max(0.0, l.leading())) / 2;
    }
};

Objets *objetsDe(const QTextDocument *d) { return d->findChild<Objets *>(); }
} // namespace

MdVue::MdVue(QWidget *parent) : QTextBrowser(parent), m_contenu(lire({}))
{
    setFrameShape(QFrame::NoFrame);
    setOpenLinks(false);
    setTextInteractionFlags(Qt::TextBrowserInteraction);
    setAcceptDrops(false);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    connect(this, &QTextBrowser::anchorClicked, this, [this](const QUrl &u) {
        if (const auto l = m_liens.value(u.toString().toInt()); !l.first.isEmpty())
            emit lienActive(l.first, l.second);
    });
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (!m_pose)
            emit deplace();
    });
    m_lisible = Theme::instance().ligneLisible();
    connect(&Theme::instance(), &Theme::ligneLisibleChangee, this, &MdVue::definirLisible);
    reconstruire();
}

QVector<int> MdVue::definirDocument(const std::shared_ptr<const Document> &d, const QJsonObject &appels)
{
    const Position p = position();
    const auto ancien = std::exchange(m_contenu, d);
    const QVector<int> suite = Document::correspondance(*ancien, *d);
    int feuille = 0;
    if (!ancien->feuilles.isEmpty() && !d->feuilles.isEmpty()) {
        feuille = suite[std::clamp(p.feuille, 0, int(suite.size()) - 1)];
        QHash<int, bool> suivis;
        for (auto i = m_appels.cbegin(); i != m_appels.cend(); ++i)
            if (const int n = suite.value(i.key(), -1); n >= 0 && d->feuilles[n].noeud->genre == Noeud::Appel)
                suivis.insert(n, i.value());
        m_appels = suivis;
    } else {
        m_appels.clear();
    }
    if (!appels.isEmpty())
        appliquerAppels(appels);
    reconstruire();
    allerA({feuille, p.decalage});
    if (!m_cherche.isEmpty()) { // les résultats ne sont plus au même endroit
        trouver();
        m_resultat = std::min(m_resultat, nbResultats() - 1);
        surligner();
        emit rechercheChangee();
    }
    return suite;
}

void MdVue::definirImages(const QHash<QString, QImage> &images)
{
    if (images.isEmpty() && m_images.isEmpty())
        return;
    const Position p = position();
    m_images = images;
    reconstruire();
    allerA(p);
}

void MdVue::definirZoom(double z)
{
    z = std::clamp(std::round(z * 100) / 100, 0.5, 3.0);
    if (z == m_zoom)
        return;
    const Position p = position();
    m_zoom = z;
    reconstruire();
    allerA(p);
    emit zoomChange();
}

// --- Mise en page ---

void MdVue::reconstruire()
{
    // Tailles en points : elles peuvent ne pas être entières.
    const double ppp = viewport()->logicalDpiY(), base = font().pointSizeF() > 0 ? font().pointSizeF() : font().pixelSize() * 72 / ppp;
    m_unite = base * m_zoom * ppp / 72 / TEXTE;
    m_point = 72 / ppp * m_unite;
    m_places.fill(-1, m_contenu->feuilles.size());
    m_zones.clear();
    m_marques.clear();
    m_tables.clear();
    m_liens = {{}}; // le rang 0 ne sert pas
    m_vierge = m_premier = true;
    m_fixe = m_marge = 0;
    m_derniereTable = nullptr;

    auto *d = new QTextDocument(this);
    d->setUndoRedoEnabled(false);
    // Réglages que QTextEdit imposerait ensuite, en refaisant toute la mise en page.
    d->setDocumentMargin(0);
    QTextOption option = document()->defaultTextOption();
    option.setWrapMode(wordWrapMode());
    d->setDefaultTextOption(option);
    d->setPageSize(QSizeF(viewport()->width(), -1));
    QFont f = font();
    f.setPointSizeF(TEXTE * m_point);
    f.setFamilies({QFontInfo(f).family(), QString::fromLatin1(EMOJIS)});
    if (m_page > 0) { // les lettres sont placées pour le papier, et non pour les pixels de l'écran
        f.setHintingPreference(QFont::PreferNoHinting);
        d->setUseDesignMetrics(true);
    }
    d->setDefaultFont(f);
    auto *objets = new Objets(d);
    objets->echelle = m_zoom / ZOOM;
    objets->unite = m_unite;
    objets->images = m_images;
    objets->hauteurMax = m_page > 0 ? m_page - 2 * INTERLIGNE * m_unite : 0;
    d->documentLayout()->registerHandler(Objet, objets);
    m_curseur = QTextCursor(d);
    m_curseur.beginEditBlock();
    calculerColonne();
    objets->largeur = m_colonne;
    for (const Noeud &n : m_contenu->racine.enfants)
        poser(n, {});
    m_largeur = -1;
    ajusterMarges(d);
    m_curseur.endEditBlock();
    m_curseur = {};

    m_pose = true;
    setExtraSelections({}); // elles visent l'ancien document
    const QPointer<QTextDocument> ancien = document();
    setDocument(d);
    delete ancien; // déjà fait par Qt pour celui d'origine
    ajusterMarges(document()); // si une barre de défilement est apparue
    ajusterBarre();
    surligner();
    m_pose = false;
    emit deplace();
}

QTextCharFormat MdVue::format(double taille, bool gras) const
{
    QTextCharFormat f;
    f.setFontPointSize(taille * m_point);
    if (gras)
        f.setFontWeight(QFont::DemiBold);
    f.setForeground(Theme::couleurs().encre);
    return f;
}

// Qt pose le texte plus bas dans la ligne que ne le veulent ces mesures : rend
// cet écart, à prendre au-dessus du bloc et à rendre au-dessous.
double MdVue::reglerLigne(QTextBlockFormat &b, const QTextCharFormat &f, double interligne, bool objets) const
{
    QFont police = m_curseur.document()->defaultFont();
    police.setPointSizeF(f.fontPointSize());
    const QFontMetricsF m(police);
    const double libre = std::max(0.0, interligne - m.height() / m_unite) / 2;
    // Hauteur fixe : un emoji ou une flèche d'une autre police ne décale pas sa
    // ligne. Avec une image ou une équation, la ligne doit pouvoir grandir.
    b.setLineHeight(m_unite * interligne, objets ? QTextBlockFormat::MinimumHeight : QTextBlockFormat::FixedHeight);
    return objets ? libre : interligne * 4 / 5 - libre - m.ascent() / m_unite;
}

// Le même écart pour une seule ligne avec des images ou des équations : elle est
// à la hauteur du texte des cellules voisines, ou plus bas si elle a besoin de place.
double MdVue::ecartObjets(const QVector<Morceau> &texte, const QTextCharFormat &base) const
{
    const QFontMetricsF m(base.font().resolve(m_curseur.document()->defaultFont()));
    double haut = 0, bas = 0;
    for (const Morceau &x : texte) {
        const bool objet = x.genre == Morceau::Image || x.genre == Morceau::Equation;
        const auto [h, b] = objet ? objetsDe(m_curseur.document())->emprise(format(x, base)) : std::pair{m.ascent(), m.descent()};
        haut = std::max(haut, h);
        bas = std::max(bas, b);
    }
    const double ligne = m_unite * INTERLIGNE, libre = std::max(0.0, ligne - m.height()) / 2;
    // Qt met au-dessus la place qui reste dans la ligne.
    return (std::max(haut, ligne - bas) - std::max(haut, libre + m.ascent())) / m_unite;
}

static bool avecObjets(const Noeud &n)
{
    return std::any_of(n.texte.begin(), n.texte.end(), [](const Morceau &m) { return m.genre == Morceau::Image || m.genre == Morceau::Equation; });
}

void MdVue::ouvrirBloc(const Contexte &k, const QTextCharFormat &f, double haut, double bas, double interligne, bool objets)
{
    QTextBlockFormat b;
    const double trop = reglerLigne(b, f, interligne, objets);
    const double ecart = std::max(0.0, m_unite * (m_fixe + (m_premier ? 0 : std::max(m_marge, haut)) - trop));
    if (m_derniereTable) { // Qt ignore la marge d'un bloc qui suit un tableau
        QTextTableFormat t = m_derniereTable->format();
        t.setBottomMargin(ecart);
        m_derniereTable->setFormat(t);
    } else {
        b.setTopMargin(ecart);
    }
    b.setLeftMargin(m_bord + m_unite * k.gauche);
    b.setRightMargin(m_bordDroit + m_unite * k.droite);
    b.setProperty(ProprieteGauche, k.gauche);
    b.setProperty(ProprieteDroite, k.droite);
    m_fixe = trop;
    m_marge = bas;
    m_premier = false;
    if (m_vierge) {
        m_curseur.setBlockFormat(b);
        m_curseur.setBlockCharFormat(f);
    } else {
        m_curseur.insertBlock(b, f);
    }
    m_vierge = false;
    m_derniereTable = nullptr;
}

QTextCharFormat MdVue::format(const Morceau &m, const QTextCharFormat &base) const
{
    // Le vrai nom de la police : après un nom générique, Qt prendrait les chiffres dans celle des emojis.
    static const QStringList code{QFontInfo(QFontDatabase::systemFont(QFontDatabase::FixedFont)).family(), QString::fromLatin1(EMOJIS)};
    QTextCharFormat f = base;
    if (m.style & Morceau::Gras)
        f.setFontWeight(QFont::DemiBold);
    if (m.style & Morceau::Italique)
        f.setFontItalic(true);
    if (m.style & Morceau::Barre)
        f.setFontStrikeOut(true);
    const double taille = base.fontPointSize() / m_point * m_unite * (m.centree ? EQUATION_CENTREE : EQUATION);
    const auto equation = m.genre == Morceau::Equation ? Equation::lire(m.texte, m.centree, taille) : nullptr;
    if (m.style & Morceau::Code || (m.genre == Morceau::Equation && !equation)) {
        f.setFontFamilies(code);
        f.setFontPointSize(base.fontPointSize() * 14 / TEXTE);
        if (m.genre == Morceau::Texte)
            f.setProperty(ProprieteCode, true);
    }
    if (m.genre == Morceau::Equation) {
        f.setObjectType(Objet);
        const QString d = m.centree ? QStringLiteral("$$") : QStringLiteral("$");
        f.setProperty(ProprieteSource, d + m.texte + d);
        if (equation) {
            f.setProperty(ProprieteEquation, taille);
            // Plus bas que les lettres, elle doit agrandir la ligne.
            if (!m.centree && equation->profondeur() > QFontMetrics(f.font()).descent())
                f.setVerticalAlignment(QTextCharFormat::AlignMiddle);
        }
    } else if (m.genre == Morceau::Image) {
        f.setObjectType(Objet);
        f.setProperty(ProprieteSource, m.texte);
        if (m_images.contains(m.image))
            f.setProperty(ProprieteImage, m.image);
        else
            f.setToolTip(tr("Image introuvable : %1").arg(m.image).toHtmlEscaped());
        if (m.largeur)
            f.setProperty(QTextFormat::ImageWidth, double(m.largeur));
    }
    return f;
}

// Largeurs du plus long mot et de la plus longue ligne, en pixels.
std::pair<double, double> MdVue::mesurer(const QVector<Morceau> &texte, const QTextCharFormat &base) const
{
    const QFont normale = m_curseur.document()->defaultFont();
    double mot = 0, ligne = 0, min = 0, max = 0;
    for (const Morceau &m : texte) {
        const QTextCharFormat f = format(m, base);
        if (m.genre == Morceau::Image || m.genre == Morceau::Equation) {
            const double l = objetsDe(m_curseur.document())->intrinsicSize(nullptr, 0, f).width();
            min = std::max(min, l);
            ligne += l;
            mot = 0;
        } else if (m.genre == Morceau::Saut) {
            ligne = mot = 0;
        } else {
            const QFontMetricsF police(f.font().resolve(normale));
            ligne += police.horizontalAdvance(m.texte) + (m.style & Morceau::Code ? 2 * ESPACE_CODE * m_unite : 0);
            const QStringList mots = m.texte.split(u' ');
            for (qsizetype i = 0; i < mots.size(); ++i) {
                mot = (i ? 0 : mot) + police.horizontalAdvance(mots[i]);
                min = std::max(min, mot);
            }
        }
        max = std::max(max, ligne);
    }
    return {std::min(min, 200 * m_unite), max};
}

void MdVue::ecrire(const QVector<Morceau> &texte, const QTextCharFormat &base, bool enBloc)
{
    const Couleurs &c = Theme::couleurs();
    // Élargit le dernier caractère écrit, sans rien ajouter au texte.
    const auto espacer = [this] {
        QTextCharFormat f;
        f.setFontLetterSpacingType(QFont::AbsoluteSpacing);
        f.setFontLetterSpacing(ESPACE_CODE * m_unite);
        m_curseur.movePosition(QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor);
        m_curseur.mergeCharFormat(f);
        m_curseur.clearSelection();
        m_curseur.movePosition(QTextCursor::EndOfBlock);
    };
    const auto enCode = [&](qsizetype i) { return i >= 0 && i < texte.size() && texte[i].genre == Morceau::Texte && texte[i].style & Morceau::Code; };
    for (qsizetype rang = 0; rang < texte.size(); ++rang) {
        const Morceau &m = texte[rang];
        QTextCharFormat f = format(m, base);
        if (!m.lien.isEmpty()) {
            f.setAnchor(true);
            f.setAnchorHref(QString::number(m_liens.size()));
            f.setForeground(c.lien);
            f.setToolTip(m.lien.toHtmlEscaped());
            m_liens.append({m.lien, m.wiki});
        }
        switch (m.genre) {
        case Morceau::Texte:
            m_curseur.insertText(QString(m.texte).replace(u'\n', QChar::LineSeparator), f);
            if (!enBloc && !m.texte.isEmpty() && enCode(rang) != enCode(rang + 1) && (enCode(rang) || rang + 1 < texte.size()))
                espacer();
            break;
        case Morceau::Saut: m_curseur.insertText(QString(QChar::LineSeparator), f); break;
        case Morceau::Image:
        case Morceau::Equation:
            m_curseur.insertText(QString(QChar::ObjectReplacementCharacter), f);
            break;
        }
    }
}

void MdVue::poserTexte(const Noeud &n, const Contexte &k, double haut, double bas)
{
    QTextCharFormat f = format(TEXTE);
    if (k.citation)
        f.setForeground(Theme::couleurs().doux);
    const bool centree = n.texte.size() == 1 && n.texte[0].genre == Morceau::Equation && n.texte[0].centree;
    ouvrirBloc(k, f, centree ? 2 : haut, centree ? 13 : bas, INTERLIGNE, avecObjets(n));
    if (centree) {
        QTextBlockFormat b = m_curseur.blockFormat();
        b.setAlignment(Qt::AlignHCenter);
        m_curseur.setBlockFormat(b);
    }
    m_places[n.numero] = m_curseur.block().position();
    ecrire(n.texte, f);
}

// Complète la zone ouverte à cette place, une fois son contenu posé.
void MdVue::fermerZone(Zone z, qsizetype place)
{
    z.table = m_derniereTable;
    z.dernier = m_curseur.block().position();
    m_zones.insert(place, z); // avant celles qu'elle contient : dessinée dessous
}

void MdVue::poser(const Noeud &n, const Contexte &k)
{
    const Couleurs &c = Theme::couleurs();
    switch (n.genre) {
    case Noeud::Titre: {
        const int i = std::clamp(n.niveau, 1, 6) - 1;
        const QTextCharFormat f = format(TITRES[i], true);
        ouvrirBloc(k, f, i == 0 ? 26 : i == 1 ? 26 : i == 2 ? 20 : 16, i == 0 ? 14 : i == 1 ? 10 : 8, LIGNES[i], avecObjets(n));
        m_places[n.numero] = m_curseur.block().position();
        ecrire(n.texte, f);
        break;
    }
    case Noeud::Paragraphe: poserTexte(n, k, 0, 12); break;
    case Noeud::Liste:
        poserListe(n, k, 0);
        m_marge = 12;
        break;
    case Noeud::Citation: {
        Zone z{n.genre, c.rail};
        z.gauche = k.gauche;
        z.droite = k.droite;
        z.haut = z.bas = 2;
        const auto place = m_zones.size();
        Contexte dedans = k;
        dedans.gauche += 17;
        dedans.citation = true;
        for (const Noeud &e : n.enfants)
            poser(e, dedans);
        if (const int f = n.premiere(); f >= 0) {
            z.premier = m_places[f];
            fermerZone(z, place);
        }
        m_marge = 12;
        break;
    }
    case Noeud::Appel: {
        Zone z{n.genre, couleurAppel(n.type)};
        z.appel = n.numero;
        z.gauche = k.gauche;
        z.droite = k.droite;
        z.haut = z.bas = 9;
        const auto place = m_zones.size();
        const bool replie = estReplie(n.numero);
        m_fixe += (m_premier ? 0 : m_marge) + 9;
        m_marge = 0;
        Contexte dedans = k;
        dedans.gauche += MARGE_APPEL;
        dedans.droite += MARGE_APPEL;
        Contexte titre = dedans;
        titre.gauche += 26; // l'icône
        titre.droite += 26; // le chevron
        QTextCharFormat f = format(TEXTE, true);
        f.setForeground(z.couleur);
        ouvrirBloc(titre, f, 0, 6, INTERLIGNE, avecObjets(n));
        z.premier = m_places[n.numero] = m_curseur.block().position();
        ecrire(n.texte, f);
        if (!replie)
            for (const Noeud &e : n.enfants)
                poser(e, dedans);
        if (!replie && !n.enfants.isEmpty() && n.enfants.last().genre == Noeud::Liste)
            z.bas += 3; // marge de sa dernière ligne
        fermerZone(z, place);
        m_fixe += z.bas;
        m_marge = 10;
        break;
    }
    case Noeud::Code: {
        Zone z{n.genre, c.creux};
        z.gauche = k.gauche;
        z.droite = k.droite;
        z.haut = z.bas = 10;
        z.ligne = LIGNE_CODE;
        const auto place = m_zones.size();
        m_fixe += (m_premier ? 0 : m_marge) + 10;
        m_marge = 0;
        Contexte dedans = k;
        dedans.gauche += MARGE_APPEL;
        dedans.droite += MARGE_APPEL;
        QTextCharFormat f = format(TEXTE);
        ouvrirBloc(dedans, f, 0, 0, LIGNE_CODE);
        z.premier = m_places[n.numero] = m_curseur.block().position();
        ecrire(n.texte, f, true);
        fermerZone(z, place);
        m_fixe += 10;
        m_marge = 12;
        break;
    }
    case Noeud::Filet: {
        ouvrirBloc(k, format(5), 18, 18, 1);
        m_places[n.numero] = m_curseur.block().position();
        Zone z{n.genre, c.trait};
        z.gauche = k.gauche;
        z.droite = k.droite;
        z.premier = m_places[n.numero];
        fermerZone(z, m_zones.size());
        break;
    }
    case Noeud::Table: poserTable(n, k); break;
    default:
        for (const Noeud &e : n.enfants)
            poser(e, k);
    }
}

void MdVue::poserListe(const Noeud &n, const Contexte &k, int niveau)
{
    int numero = n.debut;
    for (const Noeud &e : n.enfants) {
        Contexte dedans = k;
        dedans.gauche += e.tache ? RETRAIT_CASE : n.debut > 99 ? RETRAIT + 10 : RETRAIT;
        const Marque m{0, dedans.gauche, n.debut >= 0 ? QStringLiteral("%1.").arg(numero++) : QString(), e.tache, niveau};
        bool premier = true;
        const auto marquer = [&](int bloc) {
            if (std::exchange(premier, false)) {
                m_marques.append(m);
                m_marques.last().bloc = bloc;
            }
        };
        if (e.enfants.isEmpty() || e.enfants[0].genre != Noeud::Paragraphe) { // rien à côté de la puce
            ouvrirBloc(dedans, format(TEXTE), 3, 3, INTERLIGNE);
            marquer(m_curseur.block().position());
        }
        for (const Noeud &x : e.enfants) {
            if (x.genre == Noeud::Liste) {
                poserListe(x, dedans, niveau + 1);
            } else if (x.genre == Noeud::Paragraphe) {
                poserTexte(x, dedans, 3, n.serree ? 3 : 12);
                marquer(m_curseur.block().position());
            } else {
                poser(x, dedans);
            }
        }
    }
}

void MdVue::poserTable(const Noeud &n, const Contexte &k)
{
    if (n.enfants.isEmpty())
        return;
    const Couleurs &c = Theme::couleurs();
    const int rangees = int(n.enfants.size()), colonnes = std::max(1, int(n.enfants[0].enfants.size()));
    const QTextCharFormat normal = format(TEXTE), gras = format(TEXTE, true);

    QTextTableFormat t;
    t.setTopMargin(m_unite * (m_fixe + (m_premier ? 0 : m_marge)));
    t.setLeftMargin(m_bord + m_unite * k.gauche - 1); // Qt laisse un pixel autour des bords confondus
    t.setRightMargin(m_bordDroit + m_unite * k.droite - 1);
    t.setCellSpacing(0);
    t.setCellPadding(0);
    t.setBorder(1);
    t.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
    t.setBorderBrush(c.trait);
    t.setBorderCollapse(true);
    t.setWidth(QTextLength(QTextLength::PercentageLength, 100));
    t.setHeaderRowCount(1);
    if (m_vierge) { // ce bloc reste vide, avant le tableau : Qt ne lui donne pas de hauteur
        m_curseur.setBlockFormat({});
    }
    QTextTable *table = m_curseur.insertTable(rangees, colonnes, t);

    Tableau mesures{table, k.gauche, k.droite, {}, {}, {}};
    const double bords = m_unite * 24 + 2;
    for (int j = 0; j < colonnes; ++j) {
        double min = 0, max = 0;
        for (int i = 0; i < rangees; ++i) {
            if (j >= n.enfants[i].enfants.size())
                continue;
            const Noeud &cellule = n.enfants[i].enfants[j];
            QTextTableCell la = table->cellAt(i, j);
            QTextTableCellFormat fc;
            QTextBlockFormat b;
            const auto [petit, grand] = mesurer(cellule.texte, cellule.entete ? gras : normal);
            double trop = reglerLigne(b, normal, INTERLIGNE, avecObjets(cellule));
            if (avecObjets(cellule) && grand < 150 * m_unite)
                trop = ecartObjets(cellule.texte, normal);
            fc.setTopPadding(m_unite * std::max(0.0, 6 - trop));
            fc.setBottomPadding(m_unite * (6 + trop));
            fc.setLeftPadding(m_unite * 12);
            fc.setRightPadding(m_unite * 12);
            if (cellule.entete)
                fc.setBackground(c.cote);
            la.setFormat(fc);
            m_curseur = la.firstCursorPosition();
            b.setAlignment(cellule.alignement);
            m_curseur.setBlockFormat(b);
            ecrire(cellule.texte, cellule.entete ? gras : normal);
            min = std::max(min, petit);
            max = std::max(max, grand);
        }
        // En pixels entiers : arrondie par Qt, une colonne couperait son plus long mot.
        mesures.min.append(std::ceil(min + bords));
        mesures.bon.append(std::ceil((max < 150 * m_unite ? max : min) + bords));
        mesures.max.append(std::ceil(max + bords));
    }
    m_tables.append(mesures);
    // Seulement maintenant : remplir une cellule décale toutes les suivantes.
    for (int i = 0; i < rangees; ++i)
        for (int j = 0; j < std::min(colonnes, int(n.enfants[i].enfants.size())); ++j)
            m_places[n.enfants[i].enfants[j].numero] = table->cellAt(i, j).firstPosition();
    m_curseur = table->lastCursorPosition();
    m_curseur.movePosition(QTextCursor::NextBlock);
    m_curseur.setBlockFormat({});
    m_vierge = true;
    m_premier = false;
    m_derniereTable = table;
    m_fixe = 0;
    m_marge = 14;
}

void MdVue::definirLisible(bool oui)
{
    if (oui == m_lisible)
        return;
    const Position p = position();
    m_lisible = oui;
    m_pose = true;
    m_largeur = -1;
    ajusterMarges(document());
    ajusterBarre();
    allerA(p);
    m_pose = false;
    emit deplace();
}

// Le texte prend toute la largeur, ou une colonne lisible au milieu ; un grand
// tableau peut alors la dépasser, dans la place disponible.
void MdVue::calculerColonne()
{
    // En pixels entiers : une fraction de trop ferait apparaître une barre de défilement.
    const double large = viewport()->width();
    m_place = std::max(100.0, large - 2 * std::round(COTE * m_unite));
    m_colonne = m_lisible ? std::min(std::round(COLONNE * m_unite), m_place) : m_place;
    m_bord = std::floor((large - m_colonne) / 2);
    m_bordDroit = large - m_colonne - m_bord;
}

// Chaque bloc porte la marge, et non la page : Qt ne verrait pas la souris sur
// la partie d'un tableau qui dépasse de la page.
void MdVue::ajusterMarges(QTextDocument *d)
{
    if (m_largeur == viewport()->width())
        return;
    m_largeur = viewport()->width();
    calculerColonne();
    Objets *objets = objetsDe(d);
    objets->largeur = m_colonne;
    QTextCursor c(d);
    c.beginEditBlock();
    QTextFrameFormat f = d->rootFrame()->frameFormat();
    f.setTopMargin(HAUT * m_unite);
    f.setBottomMargin(BAS * m_unite);
    f.setLeftMargin(0);
    f.setRightMargin(0);
    d->rootFrame()->setFrameFormat(f);
    QVector<QTextBlock> blocs;
    for (auto i = d->rootFrame()->begin(); !i.atEnd(); ++i)
        if (const QTextBlock b = i.currentBlock(); b.isValid() && b.blockFormat().hasProperty(ProprieteGauche))
            blocs << b;
    for (const QTextBlock &b : std::as_const(blocs)) {
        QTextBlockFormat x = b.blockFormat();
        const double gauche = m_bord + m_unite * x.doubleProperty(ProprieteGauche), droite = m_bordDroit + m_unite * x.doubleProperty(ProprieteDroite);
        if (x.leftMargin() == gauche && x.rightMargin() == droite)
            continue;
        x.setLeftMargin(gauche);
        x.setRightMargin(droite);
        QTextCursor(b).setBlockFormat(x);
    }
    for (const Tableau &t : std::as_const(m_tables)) {
        const auto somme = [](const QVector<double> &l) { return std::accumulate(l.begin(), l.end(), 0.0); };
        const double min = somme(t.min), bon = somme(t.bon), max = somme(t.max);
        const double retraits = (t.gauche + t.droite) * m_unite, entiere = std::floor(m_colonne - retraits);
        double dispo = entiere, gauche = 0, droite = 0; // gauche, droite : ce qu'il laisse libre, ou dépasse
        if (!m_lisible) { // un petit tableau n'est pas étiré sur tout l'écran
            dispo = std::min(entiere, std::ceil(std::max(max, COLONNE * m_unite - retraits)));
            droite = entiere - dispo;
        } else if (retraits == 0) {
            gauche = droite = -std::floor(std::max(0.0, std::min(max, m_place) - m_colonne) / 2);
            dispo -= gauche + droite;
        }
        QTextTableFormat x = t.table->format();
        x.setLeftMargin(m_bord + t.gauche * m_unite - 1 + gauche);
        x.setRightMargin(m_bordDroit + t.droite * m_unite - 1 + droite);
        // Comme un navigateur : chacune a au moins son plus long mot, et le
        // reste est partagé selon la longueur des textes.
        const auto entre = [dispo](double de, double a, double sommeDe, double sommeA) { return de + (dispo - sommeDe) * (a - de) / (sommeA - sommeDe); };
        QList<QTextLength> largeurs;
        objets->tables[t.table].clear();
        for (qsizetype j = 0; j < t.min.size(); ++j) {
            const double l = max <= dispo  ? t.max[j] / max * dispo
                             : bon < dispo ? entre(t.bon[j], t.max[j], bon, max)
                             : min < dispo ? entre(t.min[j], t.bon[j], min, bon)
                                           : t.min[j] / min * dispo;
            largeurs << QTextLength(QTextLength::FixedLength, std::floor(l));
            objets->tables[t.table].append(std::floor(l) - m_unite * 24 - 2);
        }
        largeurs.last() = QTextLength(); // prend le reste
        x.setColumnWidthConstraints(largeurs);
        t.table->setFormat(x);
    }
    c.endEditBlock();
}

// Les arrondis de Qt peuvent faire dépasser un tableau d'un pixel : la barre
// horizontale n'est montrée que s'il y a vraiment quelque chose à voir.
void MdVue::ajusterBarre()
{
    const bool depasse = document()->size().width() > viewport()->width() + 2;
    setHorizontalScrollBarPolicy(depasse ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
}

void MdVue::resizeEvent(QResizeEvent *e)
{
    const Position p = position();
    m_pose = true;
    ajusterMarges(document()); // avant : Qt règle ensuite les barres de défilement
    QTextBrowser::resizeEvent(e);
    ajusterBarre();
    allerA(p);
    m_pose = false;
    emit deplace();
}

void MdVue::changeEvent(QEvent *e)
{
    QTextBrowser::changeEvent(e);
    if ((e->type() == QEvent::PaletteChange || e->type() == QEvent::FontChange) && m_contenu && !m_pose) {
        const Position p = position();
        reconstruire();
        allerA(p);
    }
}

// --- Positions ---

QRectF MdVue::rectangle(const QTextBlock &b) const { return document()->documentLayout()->blockBoundingRect(b); }

// Ligne d'un bloc, à la hauteur de la police du texte même si un autre caractère dépasse.
QRectF MdVue::ligne(const QTextBlock &b, int rang) const
{
    const QRectF r = rectangle(b);
    const QTextLine l = b.layout()->lineAt(rang < 0 ? b.layout()->lineCount() - 1 : rang);
    if (!l.isValid())
        return r;
    const QFontMetricsF m(document()->defaultFont());
    const QRectF t = l.naturalTextRect().translated(r.topLeft()); // Qt y place l'origine des lignes
    return {t.left(), r.top() + l.y() + l.ascent() - m.ascent(), t.width(), m.height()};
}

MdVue::Etendue MdVue::visibles() const
{
    const int x = viewport()->width() / 2;
    return {cursorForPosition({x, 0}).block().position(), cursorForPosition({x, viewport()->height()}).block().position()};
}

int MdVue::visible(int feuille) const
{
    for (const int a : m_contenu->feuilles[feuille].appels)
        if (estReplie(a))
            return a;
    return feuille;
}

MdVue::Position MdVue::position() const
{
    const int y = verticalScrollBar()->value(), ici = cursorForPosition({int(m_bord) + 2, 0}).position();
    Position r;
    if (y == 0)
        return r;
    for (int i = 0; i < m_places.size(); ++i) // dans l'ordre du texte
        if (m_places[i] >= 0) {
            if (m_places[i] > ici)
                break;
            r.feuille = i;
        }
    return estAffichee(r.feuille) ? positionDepuis(r.feuille) : r;
}

MdVue::Position MdVue::positionDepuis(int f) const
{
    return {f, (verticalScrollBar()->value() - rectangle(document()->findBlock(m_places[f])).top()) / m_unite};
}

// Qt met en page un long document par morceaux et n'allonge la barre de
// défilement qu'après coup : la fin du document resterait hors d'atteinte.
void MdVue::finirMiseEnPage()
{
    const QSizeF taille = document()->size(); // termine la mise en page
    if (verticalScrollBar()->maximum() != std::max(0, int(taille.height()) - viewport()->height()))
        emit document()->documentLayout()->documentSizeChanged(taille);
}

void MdVue::allerA(const Position &p)
{
    if (m_places.isEmpty())
        return;
    if (p == Position{})
        return verticalScrollBar()->setValue(0);
    const int demandee = std::clamp(p.feuille, 0, int(m_places.size()) - 1), f = visible(demandee);
    if (m_places[f] < 0)
        return;
    finirMiseEnPage();
    const double haut = rectangle(document()->findBlock(m_places[f])).top();
    verticalScrollBar()->setValue(qRound(haut + (f == demandee ? p.decalage : -12) * m_unite));
}

void MdVue::montrer(int feuille)
{
    if (feuille < 0 || feuille >= m_places.size())
        return;
    bool change = false;
    for (const int a : m_contenu->feuilles[feuille].appels)
        if (estReplie(a)) {
            m_appels[a] = false;
            change = true;
        }
    if (change)
        reconstruire();
    allerA({feuille, m_contenu->feuilles[feuille].noeud->genre == Noeud::Appel ? -21.0 : -12.0});
}

void MdVue::defiler(int dx, int dy)
{
    horizontalScrollBar()->setValue(horizontalScrollBar()->value() + dx);
    verticalScrollBar()->setValue(verticalScrollBar()->value() + dy);
}

void MdVue::bordDocument(bool debut)
{
    document()->size();
    verticalScrollBar()->setValue(debut ? 0 : verticalScrollBar()->maximum());
}

int MdVue::titreCourant() const
{
    if (m_places.isEmpty())
        return -1;
    const int ici = cursorForPosition({int(m_bord) + 2, qRound(40 * m_unite)}).position();
    int r = -1;
    for (int i = 0; i < m_places.size() && m_places[i] <= ici; ++i)
        if (m_places[i] >= 0 && m_contenu->feuilles[i].noeud->genre == Noeud::Titre)
            r = i;
    return r;
}

// --- Appels ---

bool MdVue::estReplie(int a) const
{
    const Noeud *n = m_contenu->feuilles[a].noeud;
    return n->pliable && m_appels.value(a, n->replie);
}

void MdVue::basculer(int a)
{
    const Position p = position();
    m_appels[a] = !estReplie(a);
    reconstruire();
    allerA(p);
}

// Un appel est reconnu par son titre et celui de sa partie : son rang change si
// le fichier est complété.
static QStringList clesAppels(const Document &d)
{
    QStringList r;
    QHash<QString, int> vues;
    QString partie;
    for (const Feuille &f : d.feuilles) {
        if (f.noeud->genre == Noeud::Titre)
            partie = f.texte;
        const QString cle = partie + u'\n' + f.texte;
        r << (f.noeud->genre == Noeud::Appel ? cle + u'\n' + QString::number(vues[cle]++) : QString());
    }
    return r;
}

QJsonObject MdVue::appels() const
{
    QJsonObject r;
    if (m_appels.isEmpty())
        return r;
    const QStringList cles = clesAppels(*m_contenu);
    for (auto i = m_appels.cbegin(); i != m_appels.cend(); ++i)
        if (i.value() != m_contenu->feuilles[i.key()].noeud->replie)
            r.insert(cles[i.key()], i.value());
    return r;
}

void MdVue::appliquerAppels(const QJsonObject &o)
{
    m_appels.clear();
    const QStringList cles = clesAppels(*m_contenu);
    for (int i = 0; i < cles.size(); ++i)
        if (const auto v = o.constFind(cles[i]); !cles[i].isEmpty() && v != o.constEnd())
            m_appels.insert(i, v->toBool());
}

int MdVue::appelSous(const QPoint &p) const
{
    const auto [de, a] = visibles();
    const QPointF ici = p + QPointF(horizontalScrollBar()->value(), verticalScrollBar()->value());
    for (const Zone &z : m_zones) {
        if (z.appel < 0 || z.premier > a || z.dernier < de || !m_contenu->feuilles[z.appel].noeud->pliable)
            continue;
        QRectF r = rectangle(z);
        r.setBottom(rectangle(document()->findBlock(z.premier)).bottom() + 6 * m_unite);
        if (r.contains(ici))
            return z.appel;
    }
    return -1;
}

void MdVue::mousePressEvent(QMouseEvent *e)
{
    m_clic = e->button() == Qt::LeftButton ? e->position().toPoint() : QPoint(-1, -1);
    QTextBrowser::mousePressEvent(e);
}

void MdVue::mouseReleaseEvent(QMouseEvent *e)
{
    QTextBrowser::mouseReleaseEvent(e);
    const QPoint p = e->position().toPoint();
    if (e->button() != Qt::LeftButton || textCursor().hasSelection() || (p - m_clic).manhattanLength() >= QApplication::startDragDistance()
        || !anchorAt(p).isEmpty())
        return;
    if (const int a = appelSous(p); a >= 0)
        basculer(a);
}

void MdVue::mouseMoveEvent(QMouseEvent *e)
{
    QTextBrowser::mouseMoveEvent(e);
    const QPoint p = e->position().toPoint();
    if (!anchorAt(p).isEmpty()) {
        m_main = false; // la main est mise par Qt
        return;
    }
    const bool main = !e->buttons() && appelSous(p) >= 0;
    if (main != m_main || (!main && viewport()->cursor().shape() == Qt::PointingHandCursor))
        viewport()->setCursor(main ? Qt::PointingHandCursor : Qt::IBeamCursor);
    m_main = main;
}

void MdVue::wheelEvent(QWheelEvent *e)
{
    if (!(e->modifiers() & Qt::ControlModifier))
        return QTextBrowser::wheelEvent(e);
    if (e->angleDelta().y())
        zoomer(e->angleDelta().y() > 0);
    e->accept();
}

void MdVue::keyPressEvent(QKeyEvent *e)
{
    auto *b = verticalScrollBar();
    if (e->key() == Qt::Key_Home && !e->modifiers())
        bordDocument(true);
    else if (e->key() == Qt::Key_End && !e->modifiers())
        bordDocument(false);
    else if (e->key() == Qt::Key_Backspace)
        b->triggerAction(QAbstractSlider::SliderPageStepSub);
    else
        QTextBrowser::keyPressEvent(e);
}

void MdVue::contextMenuEvent(QContextMenuEvent *e)
{
    if (e->reason() == QContextMenuEvent::Mouse && QGuiApplication::mouseButtons() & Qt::LeftButton)
        return; // une sélection est en cours
    const QString l = e->reason() == QContextMenuEvent::Mouse ? anchorAt(e->pos()) : QString();
    const auto [cible, wiki] = l.isEmpty() ? std::pair{QString(), false} : m_liens.value(l.toInt());
    emit menuDemande(e->globalPos(), cible, wiki);
}

// Texte seul, avec les puces et le code des équations.
QMimeData *MdVue::createMimeDataFromSelection() const
{
    const QTextCursor c = textCursor();
    QString r;
    const QTextTable *table = nullptr;
    int rangee = -1;
    for (QTextBlock b = document()->findBlock(c.selectionStart()); b.isValid() && b.position() <= c.selectionEnd(); b = b.next()) {
        QTextCursor ici(b);
        const QTextTable *t = ici.currentTable();
        const int rg = t ? t->cellAt(ici).row() : -1;
        const int de = std::max(0, c.selectionStart() - b.position()), a = std::min(b.length() - 1, c.selectionEnd() - b.position());
        if (b.text().isEmpty() && !t)
            continue;
        if (!r.isEmpty())
            r += t && t == table && rg == rangee ? u'\t' : u'\n';
        table = t;
        rangee = rg;
        const auto m = std::lower_bound(m_marques.begin(), m_marques.end(), b.position(), [](const Marque &x, int p) { return x.bloc < p; });
        if (de == 0 && m != m_marques.end() && m->bloc == b.position())
            r += QString(2 * m->niveau, u' ')
                 + (m->tache ? (m->tache == Noeud::Faite ? QStringLiteral("- [x] ") : QStringLiteral("- [ ] "))
                    : m->texte.isEmpty() ? QStringLiteral("- ")
                                         : m->texte + u' ');
        const QString t0 = b.text();
        for (int i = de; i < a; ++i) {
            if (t0[i] == QChar::ObjectReplacementCharacter) {
                ici.setPosition(b.position() + i + 1);
                r += ici.charFormat().stringProperty(ProprieteSource);
            } else {
                r += t0[i] == QChar::LineSeparator ? QChar(u'\n') : t0[i];
            }
        }
    }
    auto *m = new QMimeData;
    m->setText(r);
    return m;
}

// --- Recherche ---

void MdVue::trouver()
{
    m_resultats.clear();
    const QString mot = plier(m_cherche);
    for (int f = 0; !mot.isEmpty() && f < m_contenu->feuilles.size(); ++f) {
        QVector<int> places;
        const QString t = plier(m_contenu->feuilles[f].texte, &places);
        places.append(int(m_contenu->feuilles[f].texte.size()));
        for (qsizetype i = t.indexOf(mot); i >= 0; i = t.indexOf(mot, i + mot.size()))
            m_resultats.append({f, places[i], places[i + mot.size()] - places[i]});
    }
}

void MdVue::chercher(const QString &texte)
{
    if (texte == m_cherche)
        return;
    m_cherche = texte;
    trouver();
    m_resultat = -1;
    if (!m_resultats.isEmpty()) { // le premier à partir d'ici
        const auto r = std::lower_bound(m_resultats.begin(), m_resultats.end(), position().feuille, [](const Resultat &x, int f) { return x.feuille < f; });
        m_resultat = int(r - m_resultats.begin()) - 1;
        return resultatSuivant(true);
    }
    surligner();
    emit rechercheChangee();
}

void MdVue::chercherPassage(const QStringList &termes, int feuille)
{
    for (const QString &t : termes) {
        m_cherche = t;
        trouver();
        if (!m_resultats.isEmpty())
            break;
    }
    const auto r = std::lower_bound(m_resultats.begin(), m_resultats.end(), feuille, [](const Resultat &x, int f) { return x.feuille < f; });
    m_resultat = int(r - m_resultats.begin()) - 1;
    if (!m_resultats.isEmpty())
        return resultatSuivant(true);
    surligner();
    emit rechercheChangee();
}

void MdVue::resultatSuivant(bool avant)
{
    const int n = nbResultats();
    if (!n)
        return;
    m_resultat = (m_resultat + (avant ? 1 : -1) + n) % n;
    const Resultat r = m_resultats[m_resultat];
    if (visible(r.feuille) != r.feuille)
        montrer(r.feuille);
    document()->size();
    const QTextBlock b = document()->findBlock(m_places[r.feuille]);
    const QTextLine l = b.layout()->lineForTextPosition(r.debut);
    const QRectF ici = ligne(b, l.isValid() ? l.lineNumber() : 0);
    const double y = verticalScrollBar()->value(), h = viewport()->height();
    if (ici.top() < y + 10 || ici.bottom() > y + h - 10)
        verticalScrollBar()->setValue(qRound(ici.center().y() - h / 3));
    surligner();
    emit rechercheChangee();
}

void MdVue::surligner()
{
    QList<ExtraSelection> l;
    for (int i = 0; i < m_resultats.size(); ++i) {
        const Resultat &r = m_resultats[i];
        if (m_places.value(r.feuille, -1) < 0)
            continue;
        ExtraSelection s;
        s.cursor = QTextCursor(document());
        s.cursor.setPosition(m_places[r.feuille] + r.debut);
        s.cursor.setPosition(m_places[r.feuille] + r.debut + r.longueur, QTextCursor::KeepAnchor);
        s.format.setBackground(i == m_resultat ? QColor(255, 120, 0, 130) : QColor(255, 220, 0, 100)); // comme dans les PDF
        l << s;
    }
    setExtraSelections(l);
}

// --- Dessin ---

QRectF MdVue::rectangle(const Zone &z) const
{
    const double gauche = m_bord + z.gauche * m_unite, droite = viewport()->width() - m_bordDroit - z.droite * m_unite;
    const double demi = z.ligne / 2 * m_unite, haut = ligne(document()->findBlock(z.premier)).center().y() - demi;
    double bas;
    if (z.table)
        bas = document()->documentLayout()->frameBoundingRect(z.table).bottom() - z.table->format().bottomMargin();
    else
        bas = ligne(document()->findBlock(z.dernier), -1).center().y() + demi;
    return QRectF(QPointF(gauche, haut - z.haut * m_unite), QPointF(droite, bas + z.bas * m_unite));
}

void MdVue::paintEvent(QPaintEvent *e)
{
    {
        QPainter g(viewport());
        g.translate(-horizontalScrollBar()->value(), -verticalScrollBar()->value());
        dessinerFonds(g, visibles());
    }
    QTextBrowser::paintEvent(e);
    QPainter g(viewport());
    g.translate(-horizontalScrollBar()->value(), -verticalScrollBar()->value());
    dessinerMarques(g, visibles());
}

void MdVue::dessinerFonds(QPainter &g, Etendue visibles) const
{
    const Couleurs &c = Theme::couleurs();
    const auto [de, a] = visibles;
    for (const Zone &z : m_zones) {
        if (z.premier > a || z.dernier < de)
            continue;
        const QRectF r = rectangle(z);
        if (z.genre == Noeud::Appel)
            Style::arrondi(&g, r, 8 * m_unite, Style::melange(c.fond, z.couleur, 0.11));
        else if (z.genre == Noeud::Code)
            Style::arrondi(&g, r, 8 * m_unite, z.couleur);
        else if (z.genre == Noeud::Citation)
            g.fillRect(QRectF(r.left(), r.top(), 3 * m_unite, r.height()), z.couleur);
        else
            g.fillRect(QRectF(r.left(), std::round(r.center().y()), r.width(), 1), z.couleur);
    }
    // Code au milieu d'un texte.
    for (QTextBlock b = document()->findBlock(de); b.isValid() && b.position() <= a; b = b.next()) {
        const bool bloc = std::any_of(m_zones.begin(), m_zones.end(), [&](const Zone &z) { return z.genre == Noeud::Code && z.premier == b.position(); });
        if (bloc)
            continue;
        for (auto i = b.begin(); !i.atEnd(); ++i) {
            if (!i.fragment().charFormat().boolProperty(ProprieteCode))
                continue;
            const int debut = i.fragment().position() - b.position();
            int fin = debut + i.fragment().length();
            for (auto s = i; !(++s).atEnd() && s.fragment().charFormat().boolProperty(ProprieteCode); i = s)
                fin += s.fragment().length();
            const QPointF la = rectangle(b).topLeft();
            for (int n = 0; n < b.layout()->lineCount(); ++n) {
                const QTextLine l = b.layout()->lineAt(n);
                const int d = std::max(debut, l.textStart()), x = std::min(fin, l.textStart() + l.textLength());
                if (d >= x)
                    continue;
                const QRectF t = ligne(b, n);
                Style::arrondi(&g, QRectF(QPointF(la.x() + l.cursorToX(d) - ESPACE_CODE * m_unite, t.top()), QPointF(la.x() + l.cursorToX(x), t.bottom())),
                               4 * m_unite, c.creux);
            }
        }
    }
}

void MdVue::dessinerMarques(QPainter &g, Etendue visibles) const
{
    const Couleurs &c = Theme::couleurs();
    const auto [de, a] = visibles;
    const double u = m_unite, bord = m_bord;
    g.setRenderHint(QPainter::Antialiasing);
    g.setFont(document()->defaultFont());
    for (auto m = std::lower_bound(m_marques.begin(), m_marques.end(), de, [](const Marque &x, int p) { return x.bloc < p; });
         m != m_marques.end() && m->bloc <= a; ++m) {
        const QRectF l = ligne(document()->findBlock(m->bloc));
        const double x = bord + m->x * u, y = l.center().y();
        if (m->tache) {
            const QRectF r(x - 25 * u, y - 8 * u, 16 * u, 16 * u);
            const bool faite = m->tache == Noeud::Faite;
            Style::arrondi(&g, r.adjusted(0.5, 0.5, -0.5, -0.5), 4 * u, faite ? c.accent : QColor(), faite ? c.accent : c.doux);
            if (faite) {
                g.setPen(QPen(Qt::black, 1.6 * u, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                g.setBrush(Qt::NoBrush);
                g.drawPolyline(QPolygonF{r.topLeft() + QPointF(4.6, 8.3) * u, r.topLeft() + QPointF(7, 10.6) * u, r.topLeft() + QPointF(11.4, 5.6) * u});
            }
        } else if (m->texte.isEmpty()) {
            g.setPen(m->niveau % 2 ? QPen(c.doux, 1.2 * u) : QPen(Qt::NoPen));
            g.setBrush(m->niveau % 2 ? QBrush() : QBrush(c.doux));
            const double rayon = (m->niveau % 2 ? 2.2 : 2.6) * u;
            g.drawEllipse(QPointF(x - 10.5 * u, y + 0.5 * u), rayon, rayon);
        } else {
            g.setPen(c.doux);
            g.drawText(QRectF(x - 60 * u, y - 20 * u, 53 * u, 40 * u), Qt::AlignRight | Qt::AlignVCenter, m->texte);
        }
    }
    for (const Zone &z : m_zones) {
        if (z.appel < 0 || z.premier > a || z.dernier < de)
            continue;
        const QTextBlock b = document()->findBlock(z.premier);
        const QRectF un = ligne(b), fin = ligne(b, -1);
        dessinerIcone(&g, QRectF(bord + (z.gauche + MARGE_APPEL) * u, un.center().y() - 9 * u, 18 * u, 18 * u), QStringLiteral("info"), z.couleur);
        if (m_contenu->feuilles[z.appel].noeud->pliable && (m_page == 0 || estReplie(z.appel)))
            dessinerIcone(&g, QRectF(fin.right() + 8 * u, fin.center().y() - 9 * u, 18 * u, 18 * u),
                          estReplie(z.appel) ? QStringLiteral("plie") : QStringLiteral("deplie"), z.couleur);
    }
}

// --- Impression ---

QVector<std::pair<double, double>> MdVue::coupes(double hauteur) const
{
    // Ce qui ne se coupe pas : une ligne, avec son image ou son équation, ou une
    // rangée de tableau. suite : à garder avec ce qui la suit.
    struct Bande { double haut, bas; bool suite; };
    QVector<Bande> l;
    QSet<int> titres;
    for (int i = 0; i < m_places.size(); ++i)
        if (const auto g = m_contenu->feuilles[i].noeud->genre; m_places[i] >= 0 && (g == Noeud::Titre || g == Noeud::Appel))
            titres.insert(m_places[i]);
    const QTextTable *table = nullptr;
    int rangee = -1;
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next()) {
        const QRectF r = rectangle(b);
        const QTextTable *t = QTextCursor(b).currentTable();
        if (t) {
            const QTextTableCell cellule = t->cellAt(b.position());
            const auto f = cellule.format().toTableCellFormat();
            const Bande x{r.top() - f.topPadding() - 1, r.bottom() + f.bottomPadding() + (cellule.row() == t->rows() - 1 ? 2 : 1), cellule.row() == 0 && t->rows() > 1};
            if (t == table && cellule.row() == rangee)
                l.last() = {std::min(l.last().haut, x.haut), std::max(l.last().bas, x.bas), x.suite};
            else
                l.append(x);
            rangee = cellule.row();
        } else if (r.height() > 0) {
            for (int i = 0; i < b.layout()->lineCount(); ++i) {
                const QTextLine x = b.layout()->lineAt(i);
                l.append({r.top() + x.y(), r.top() + x.y() + x.height(), titres.contains(b.position())});
            }
        }
        table = t;
    }
    if (l.isEmpty())
        return {{0, 0}};
    // Le fond d'un appel ou d'un code reste avec sa première et sa dernière ligne.
    const QVector<Bande> lignes = l;
    for (const Zone &z : m_zones) {
        const QRectF r = rectangle(z);
        const auto une = std::find_if(lignes.begin(), lignes.end(), [&](const Bande &x) { return x.haut >= r.top() - 1; });
        if (une != lignes.end())
            l[une - lignes.begin()].haut = std::min(l[une - lignes.begin()].haut, r.top());
        const auto autre = std::find_if(lignes.rbegin(), lignes.rend(), [&](const Bande &x) { return x.bas <= r.bottom() + 1; });
        if (autre != lignes.rend())
            l[lignes.rend() - autre - 1].bas = std::max(l[lignes.rend() - autre - 1].bas, r.bottom());
    }
    for (qsizetype i = 1; i < l.size();) {
        if (l[i].haut >= l[i - 1].bas - 1) {
            ++i;
            continue;
        }
        l[i - 1] = {std::min(l[i - 1].haut, l[i].haut), std::max(l[i - 1].bas, l[i].bas), l[i].suite};
        l.removeAt(i);
    }

    QVector<std::pair<double, double>> r;
    double haut = l.first().haut;
    qsizetype premiere = 0; // de la page en cours
    for (qsizetype i = 0; i < l.size();) {
        if (l[i].bas <= haut + hauteur) {
            ++i;
            continue;
        }
        qsizetype j = i;
        while (j > premiere && l[j - 1].suite)
            --j;
        if (j == premiere)
            j = i;
        if (j > premiere) {
            r.append({haut, l[j - 1].bas});
            haut = l[j].haut;
            premiere = i = j;
        } else { // plus haute qu'une page : coupée malgré tout
            r.append({haut, haut + hauteur});
            haut += hauteur;
        }
    }
    r.append({haut, l.last().bas});
    return r;
}

int MdVue::imprimer(QPrinter &p) const
{
    const Theme::Papier clair;
    p.setResolution(logicalDpiY()); // mêmes unités qu'à l'écran ; le texte et les traits restent vectoriels
    const QSizeF page = p.pageRect(QPrinter::DevicePixel).size();
    const double marge = HAUT;
    MdVue v; // jamais montrée
    v.setPalette(Theme::palettePapier());
    v.setFont(font());
    v.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    v.resize(int(page.width()), 100);
    QResizeEvent taille(v.size(), {});
    QCoreApplication::sendEvent(&v, &taille); // sinon attendue jusqu'à son affichage
    v.m_page = page.height() - 2 * marge;
    v.m_lisible = false;
    v.m_zoom = 1;
    v.m_images = m_images;
    v.m_appels = m_appels;
    v.m_contenu = m_contenu;
    v.reconstruire();
    v.document()->size(); // termine la mise en page

    const auto pages = v.coupes(v.m_page);
    QPainter g;
    if (!g.begin(&p))
        return -1;
    const QPageRanges voulues = p.pageRanges();
    int n = 0;
    for (int i = 0; i < pages.size(); ++i) {
        if (!voulues.isEmpty() && !voulues.contains(i + 1))
            continue;
        if (n++ > 0)
            p.newPage();
        const auto [haut, bas] = pages[i];
        const auto *forme = v.document()->documentLayout();
        const auto bloc = [&, forme](double y) { return v.document()->findBlock(std::max(0, forme->hitTest({page.width() / 2, y}, Qt::FuzzyHit))).position(); };
        const Etendue visibles{bloc(haut), bloc(bas)};
        QAbstractTextDocumentLayout::PaintContext contexte;
        contexte.palette = v.palette();
        contexte.clip = QRectF(0, haut, page.width(), bas - haut);
        g.save();
        g.translate(0, marge - haut);
        g.setClipRect(contexte.clip);
        v.dessinerFonds(g, visibles);
        v.document()->documentLayout()->draw(&g, contexte);
        v.dessinerMarques(g, visibles);
        g.restore();
    }
    return g.end() ? n : -1;
}

#include "MdVue.moc"
