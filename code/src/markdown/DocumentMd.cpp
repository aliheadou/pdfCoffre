#include "DocumentMd.h"
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QTextDocumentFragment>
#include <algorithm>
#include <md4c.h>
#include <utility>

namespace Markdown {
namespace {
// md4c ne connaît pas toute la syntaxe d'Obsidian. Les liens [[…]] et les
// équations lui sont cachés derrière un repère : DEBUT, un rang, FIN.
constexpr QChar DEBUT(0xE000), FIN(0xE001);
constexpr ushort CHIFFRE = 0xE010;
constexpr int PROFONDEUR = 60; // au-delà, les blocs ne s'emboîtent plus

struct Repere {
    QString source; // texte remplacé, à rendre s'il est dans du code
    Morceau morceau;
};

struct Source {
    QString texte;
    QVector<Repere> reperes;

    QString cacher(const QString &origine, const Morceau &m)
    {
        QString r(DEBUT);
        for (const QChar c : QString::number(reperes.size()))
            r += QChar(CHIFFRE + c.digitValue());
        reperes.append({origine, m});
        return r + FIN;
    }
};

bool echappe(const QString &s, qsizetype i)
{
    int n = 0;
    while (--i >= 0 && s[i] == u'\\')
        ++n;
    return n % 2;
}

Morceau lienWiki(const QString &interieur, bool integre)
{
    Morceau m;
    m.wiki = true;
    qsizetype barre = interieur.indexOf(u'|');
    QString cible = interieur.left(barre), texte = barre < 0 ? QString() : interieur.mid(barre + 1).trimmed();
    if (barre > 0 && cible.endsWith(u'\\')) // barre échappée, dans un tableau
        cible.chop(1);
    cible = cible.trimmed();
    if (integre && estImage(cible.section(u'#', 0, 0))) {
        m.genre = Morceau::Image;
        m.image = cible.section(u'#', 0, 0);
        m.largeur = texte.section(u'x', 0, 0).toInt();
        m.texte = m.image.section(u'/', -1);
        return m;
    }
    m.lien = cible;
    m.texte = !texte.isEmpty() ? texte : (cible.startsWith(u'#') ? cible.mid(1) : cible).replace(u'#', QStringLiteral(" > "));
    return m;
}

// Profondeur de citation d'une ligne, et où commence son contenu.
std::pair<int, qsizetype> citation(QStringView l)
{
    int n = 0;
    qsizetype i = 0;
    for (;;) {
        qsizetype k = i;
        while (k < l.size() && k - i < 4 && l[k] == u' ')
            ++k;
        if (k >= l.size() || l[k] != u'>')
            return {n, i};
        ++n;
        i = k + 1;
        if (i < l.size() && l[i] == u' ')
            ++i;
    }
}

qsizetype repetition(const QString &s, qsizetype i)
{
    qsizetype n = 0;
    while (i + n < s.size() && s[i + n] == s[i])
        ++n;
    return n;
}

Source preparer(QString s)
{
    s.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
    s.replace(DEBUT, QChar::ReplacementCharacter).replace(FIN, QChar::ReplacementCharacter);
    // En-tête de propriétés : Obsidian ne l'affiche pas dans le texte.
    static const QRegularExpression proprietes(QStringLiteral("\\A---[ \\t]*\\n(?:.*\\n)*?(?:---|\\.\\.\\.)[ \\t]*(?:\\n|\\z)"));
    if (s.startsWith(u"---"))
        s.remove(proprietes);

    Source r;
    r.texte.reserve(s.size());
    QChar cloture;          // du bloc de code en cours ; nul : aucun
    qsizetype longueur = 0; // de cette clôture
    int profondeur = 0;
    bool sansDoubles = false; // plus de $$ plus loin
    for (qsizetype i = 0; i < s.size();) {
        // Début de ligne.
        qsizetype fin = s.indexOf(u'\n', i);
        if (fin < 0)
            fin = s.size();
        const QStringView ligne = QStringView(s).mid(i, fin - i);
        const auto [n, corps] = citation(ligne);
        const QStringView contenu = ligne.mid(corps).trimmed();
        const bool barriere = contenu.startsWith(u"```") || contenu.startsWith(u"~~~");
        const qsizetype combien = barriere ? repetition(contenu.toString(), 0) : 0;
        if (!cloture.isNull()) {
            if (n < profondeur) { // la citation qui contenait ce code est finie
                cloture = {};
            } else {
                if (barriere && contenu[0] == cloture && combien >= longueur && contenu.size() == combien)
                    cloture = {};
                r.texte += QStringView(s).mid(i, fin + 1 - i);
                i = fin + 1;
                continue;
            }
        }
        if (barriere && !(contenu[0] == u'`' && contenu.mid(combien).contains(u'`'))) {
            cloture = contenu[0];
            longueur = combien;
            profondeur = n;
            r.texte += QStringView(s).mid(i, fin + 1 - i);
            i = fin + 1;
            continue;
        }
        // Texte de la ligne. Ce qui n'a pas été trouvé une fois ne l'est pas plus loin :
        // sans cela, une longue suite de « $ » prendrait un temps démesuré.
        QSet<qsizetype> sansFin; // longueurs d'accents graves jamais refermées
        bool sansDollar = false, sansCrochets = false;
        for (; i < fin;) {
            const QChar c = s[i];
            if (c == u'\\' && i + 1 < fin) {
                r.texte += QStringView(s).mid(i, 2);
                i += 2;
            } else if (c == u'`') {
                const qsizetype k = repetition(s, i);
                qsizetype j = sansFin.contains(k) ? fin : i + k;
                while (j < fin) {
                    const qsizetype autre = s[j] == u'`' ? repetition(s, j) : 0;
                    if (autre == k)
                        break;
                    j += std::max<qsizetype>(1, autre);
                }
                if (j >= fin)
                    sansFin.insert(k);
                const qsizetype apres = j < fin ? j + k : i + k;
                r.texte += QStringView(s).mid(i, apres - i);
                i = apres;
            } else if (c == u'[' && i + 1 < fin && s[i + 1] == u'[') {
                const qsizetype j = sansCrochets ? -1 : QStringView(s).left(fin).indexOf(u"]]", i + 2);
                sansCrochets = j < 0;
                const QString dedans = j < 0 || QStringView(s).mid(i + 2, 2) == u"[[" ? QString() : s.mid(i + 2, j - i - 2);
                if (dedans.trimmed().isEmpty() || dedans.contains(u"[[")) {
                    r.texte += c;
                    ++i;
                    continue;
                }
                const bool integre = r.texte.endsWith(u'!') && !echappe(r.texte, r.texte.size() - 1);
                if (integre)
                    r.texte.chop(1);
                r.texte += r.cacher((integre ? QStringLiteral("!") : QString()) + s.mid(i, j + 2 - i), lienWiki(dedans, integre));
                i = j + 2;
            } else if (c == u'$') {
                const bool centree = i + 1 < s.size() && s[i + 1] == u'$';
                const qsizetype debut = i + (centree ? 2 : 1);
                qsizetype j = -1;
                if (centree) {
                    j = sansDoubles ? -1 : s.indexOf(QStringLiteral("$$"), debut);
                    sansDoubles = j < 0;
                } else if (!sansDollar && debut < fin && !s[debut].isSpace()) { // « 5 $ et 10 $ » n'est pas une équation
                    for (j = debut; j < fin; ++j)
                        if (s[j] == u'$' && !echappe(s, j) && !s[j - 1].isSpace() && !(j + 1 < s.size() && s[j + 1].isDigit()))
                            break;
                    sansDollar = j >= fin;
                    j = sansDollar || j == debut ? -1 : j;
                }
                if (j < 0) {
                    r.texte += QStringView(s).mid(i, debut - i);
                    i = debut;
                    continue;
                }
                Morceau m;
                m.genre = Morceau::Equation;
                m.centree = centree;
                QStringList lignes = s.mid(debut, j - debut).split(u'\n');
                for (qsizetype k = 1; k < lignes.size() && n; ++k) // dans une citation
                    lignes[k] = lignes[k].mid(citation(lignes[k]).second);
                m.texte = lignes.join(u'\n').trimmed();
                const qsizetype apres = j + (centree ? 2 : 1);
                if (m.texte.isEmpty()) {
                    r.texte += QStringView(s).mid(i, apres - i);
                } else {
                    r.texte += r.cacher(s.mid(i, apres - i), m);
                }
                i = apres;
                if (i > fin) {
                    fin = s.indexOf(u'\n', i);
                    if (fin < 0)
                        fin = s.size();
                }
            } else {
                r.texte += c;
                ++i;
            }
        }
        if (fin < s.size())
            r.texte += u'\n';
        i = fin + 1;
    }
    return r;
}

// --- Lecture par md4c ---

struct Lecteur {
    Source source;
    QVector<Noeud *> pile; // des ouverts ; les enfants d'un nœud ouvert ne bougent plus
    Noeud racine;
    int trop = 0; // blocs ignorés, trop emboîtés
    int style = 0;
    QStringList liens;
    QVector<bool> liensWiki;
    int image = 0;
    Morceau imageEnCours;
    QString html;
    bool dansHtml = false;

    QString rendre(const QString &t, QVector<Morceau> *morceaux = nullptr) const
    {
        QString r;
        for (qsizetype i = 0; i < t.size(); ++i) {
            const qsizetype f = t[i] == DEBUT ? t.indexOf(FIN, i) : -1;
            if (f < 0) {
                r += t[i];
                continue;
            }
            int n = 0;
            for (qsizetype k = i + 1; k < f; ++k)
                n = n * 10 + (t[k].unicode() - CHIFFRE);
            const Repere &p = source.reperes[n];
            if (morceaux) {
                if (!r.isEmpty())
                    morceaux->append({Morceau::Texte, 0, std::exchange(r, {})});
                morceaux->append(p.morceau);
            } else {
                r += p.source;
            }
            i = f;
        }
        if (morceaux && !r.isEmpty())
            morceaux->append({Morceau::Texte, 0, r});
        return r;
    }

    static QString entite(const QString &e)
    {
        static thread_local QHash<QString, QString> connues;
        auto i = connues.find(e);
        if (i == connues.end())
            i = connues.insert(e, e == u"&nbsp;" ? QString(QChar::Nbsp) : QTextDocumentFragment::fromHtml(e).toPlainText());
        return *i;
    }

    QString attribut(const MD_ATTRIBUTE &a) const
    {
        QString r;
        for (int i = 0; a.text && a.substr_offsets[i] < a.size; ++i) {
            const auto de = a.substr_offsets[i];
            const QString t = QString::fromUtf8(a.text + de, a.substr_offsets[i + 1] - de);
            r += a.substr_types[i] == MD_TEXT_ENTITY ? entite(t) : t;
        }
        return rendre(r);
    }

    Noeud *ouvrir(Noeud::Genre g)
    {
        auto &e = pile.last()->enfants;
        e.append(Noeud{});
        e.last().genre = g;
        pile.append(&e.last());
        return pile.last();
    }

    // Le texte d'une liste serrée arrive sans paragraphe : on lui en donne un.
    QVector<Morceau> &texte()
    {
        Noeud *n = pile.last();
        if (n->aTexte())
            return n->texte;
        if (n->enfants.isEmpty() || n->enfants.last().genre != Noeud::Paragraphe || !n->enfants.last().serree) {
            n->enfants.append(Noeud{});
            n->enfants.last().genre = Noeud::Paragraphe;
        }
        return n->enfants.last().texte;
    }

    void ajouter(Morceau m)
    {
        m.style |= style;
        if (m.lien.isEmpty() && !liens.isEmpty()) {
            m.lien = liens.last();
            m.wiki = false;
        }
        auto &t = texte();
        if (m.genre == Morceau::Texte && !t.isEmpty()) {
            Morceau &a = t.last();
            if (a.genre == Morceau::Texte && a.style == m.style && a.lien == m.lien && a.wiki == m.wiki && (m.lien.isEmpty() || !m.wiki)) {
                a.texte += m.texte;
                return;
            }
        }
        t.append(m);
    }

    int bloc(MD_BLOCKTYPE type, void *d)
    {
        if (trop || pile.size() > PROFONDEUR) {
            ++trop;
            return 0;
        }
        switch (type) {
        case MD_BLOCK_DOC: pile = {&racine}; break;
        case MD_BLOCK_QUOTE: ouvrir(Noeud::Citation); break;
        case MD_BLOCK_UL: ouvrir(Noeud::Liste)->serree = static_cast<MD_BLOCK_UL_DETAIL *>(d)->is_tight; break;
        case MD_BLOCK_OL: {
            const auto *o = static_cast<MD_BLOCK_OL_DETAIL *>(d);
            Noeud *n = ouvrir(Noeud::Liste);
            n->serree = o->is_tight;
            n->debut = int(std::min(o->start, 999999999u));
            break;
        }
        case MD_BLOCK_LI: {
            const auto *l = static_cast<MD_BLOCK_LI_DETAIL *>(d);
            ouvrir(Noeud::Element)->tache = !l->is_task ? Noeud::Aucune : l->task_mark == ' ' ? Noeud::AFaire : Noeud::Faite;
            break;
        }
        case MD_BLOCK_HR: ouvrir(Noeud::Filet); break;
        case MD_BLOCK_H: ouvrir(Noeud::Titre)->niveau = int(static_cast<MD_BLOCK_H_DETAIL *>(d)->level); break;
        case MD_BLOCK_CODE: ouvrir(Noeud::Code); break;
        case MD_BLOCK_HTML:
            ouvrir(Noeud::Code);
            dansHtml = true;
            break;
        case MD_BLOCK_P: ouvrir(Noeud::Paragraphe)->serree = false; break;
        case MD_BLOCK_TABLE: ouvrir(Noeud::Table); break;
        case MD_BLOCK_THEAD:
        case MD_BLOCK_TBODY: break;
        case MD_BLOCK_TR: ouvrir(Noeud::Rangee); break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD: {
            Noeud *n = ouvrir(Noeud::Cellule);
            n->entete = type == MD_BLOCK_TH;
            const auto a = static_cast<MD_BLOCK_TD_DETAIL *>(d)->align;
            n->alignement = a == MD_ALIGN_CENTER ? Qt::AlignHCenter : a == MD_ALIGN_RIGHT ? Qt::AlignRight : Qt::AlignLeft;
            break;
        }
        }
        return 0;
    }

    int finBloc(MD_BLOCKTYPE type)
    {
        if (trop) {
            --trop;
            return 0;
        }
        if (type == MD_BLOCK_THEAD || type == MD_BLOCK_TBODY || type == MD_BLOCK_DOC)
            return 0;
        if (type == MD_BLOCK_HTML) {
            dansHtml = false;
            static const QRegularExpression commentaire(QStringLiteral("<!--.*?(?:-->|\\z)"), QRegularExpression::DotMatchesEverythingOption);
            const QString t = std::exchange(html, {}).remove(commentaire).trimmed();
            pile.last()->texte = {{Morceau::Texte, Morceau::Code, t}};
            pile.removeLast();
            if (t.isEmpty())
                pile.last()->enfants.removeLast();
            return 0;
        }
        if (type == MD_BLOCK_CODE)
            for (Morceau &m : pile.last()->texte) // une seule portion
                if (m.texte.endsWith(u'\n'))
                    m.texte.chop(1);
        pile.removeLast();
        return 0;
    }

    int portion(MD_SPANTYPE type, void *d, bool entree)
    {
        const auto drapeau = [&](int s) { style = entree ? style | s : style & ~s; };
        switch (type) {
        case MD_SPAN_EM: drapeau(Morceau::Italique); break;
        case MD_SPAN_STRONG: drapeau(Morceau::Gras); break;
        case MD_SPAN_DEL: drapeau(Morceau::Barre); break;
        case MD_SPAN_CODE: drapeau(Morceau::Code); break;
        case MD_SPAN_A:
            if (entree) {
                const auto *a = static_cast<MD_SPAN_A_DETAIL *>(d);
                liens << attribut(a->href);
            } else {
                liens.removeLast();
            }
            break;
        case MD_SPAN_IMG:
            if (entree && image++ == 0) {
                imageEnCours = {Morceau::Image};
                imageEnCours.image = attribut(static_cast<MD_SPAN_IMG_DETAIL *>(d)->src);
            } else if (!entree && --image == 0) {
                Morceau m = std::exchange(imageEnCours, {});
                static const QRegularExpression taille(QStringLiteral("\\|?(\\d+)(?:x\\d+)?\\z")); // ![texte|300](…)
                if (const auto t = taille.match(m.texte); t.hasMatch() && (t.capturedStart() == 0 || m.texte[t.capturedStart()] == u'|')) {
                    m.largeur = t.captured(1).toInt();
                    m.texte.truncate(t.capturedStart());
                }
                if (estAdresse(m.image)) { // jamais téléchargée : un simple lien
                    m.genre = Morceau::Texte;
                    m.lien = m.image;
                    if (m.texte.isEmpty())
                        m.texte = m.image;
                } else if (m.texte.isEmpty()) {
                    m.texte = m.image.section(u'/', -1);
                }
                ajouter(m);
            }
            break;
        default: break;
        }
        return 0;
    }

    int texteLu(MD_TEXTTYPE type, const QString &t)
    {
        if (trop && pile.isEmpty())
            return 0;
        if (dansHtml) {
            html += rendre(t);
            return 0;
        }
        if (image) {
            imageEnCours.texte += type == MD_TEXT_ENTITY ? entite(t) : type == MD_TEXT_BR || type == MD_TEXT_SOFTBR ? QStringLiteral(" ") : rendre(t);
            return 0;
        }
        switch (type) {
        case MD_TEXT_BR:
        case MD_TEXT_SOFTBR: ajouter({Morceau::Saut}); break; // comme Obsidian : un retour à la ligne se voit
        case MD_TEXT_NULLCHAR: ajouter({Morceau::Texte, 0, QString(QChar::ReplacementCharacter)}); break;
        case MD_TEXT_ENTITY: ajouter({Morceau::Texte, 0, entite(t)}); break;
        case MD_TEXT_CODE: {
            QString c = rendre(t);
            if (pile.last()->genre == Noeud::Cellule)
                c.replace(QStringLiteral("\\|"), QStringLiteral("|"));
            ajouter({Morceau::Texte, Morceau::Code, c});
            break;
        }
        case MD_TEXT_HTML: {
            static const QRegularExpression saut(QStringLiteral("\\A<br\\s*/?>\\z"), QRegularExpression::CaseInsensitiveOption);
            if (saut.match(t).hasMatch())
                ajouter({Morceau::Saut});
            else if (!t.startsWith(u"<!--"))
                ajouter({Morceau::Texte, 0, rendre(t)});
            break;
        }
        default: {
            QVector<Morceau> l;
            rendre(t, &l);
            for (const Morceau &m : std::as_const(l))
                ajouter(m);
        }
        }
        return 0;
    }
};

// --- Ce qu'Obsidian ajoute aux blocs ---

QString nomDuType(const QString &type)
{
    QString t = type;
    return t.isEmpty() ? t : t[0].toUpper() + t.mid(1);
}

// « > [!abstract]- Titre » : un appel, et non une citation.
void reconnaitreAppel(Noeud &n)
{
    if (n.enfants.isEmpty() || n.enfants[0].genre != Noeud::Paragraphe || n.enfants[0].texte.isEmpty())
        return;
    auto &t = n.enfants[0].texte;
    static const QRegularExpression debut(QStringLiteral("\\A\\[!([^\\]\\n]+)\\]([+-]?)[ \\t]*"));
    const auto r = t[0].genre == Morceau::Texte && !t[0].style && t[0].lien.isEmpty() ? debut.match(t[0].texte) : QRegularExpressionMatch();
    if (!r.hasMatch())
        return;
    n.genre = Noeud::Appel;
    n.type = r.captured(1).section(u'|', 0, 0).trimmed().toLower();
    n.pliable = !r.captured(2).isEmpty();
    n.replie = r.captured(2) == u"-";
    t[0].texte.remove(0, r.capturedLength());
    qsizetype fin = 0;
    while (fin < t.size() && t[fin].genre != Morceau::Saut)
        ++fin;
    n.texte = t.mid(0, fin);
    if (!n.texte.isEmpty() && n.texte[0].texte.isEmpty() && n.texte[0].genre == Morceau::Texte)
        n.texte.removeFirst();
    if (n.texte.isEmpty())
        n.texte = {{Morceau::Texte, 0, nomDuType(n.type)}};
    t.remove(0, std::min(fin + 1, t.size()));
    if (t.isEmpty())
        n.enfants.removeFirst();
}

// L'ancre ^id finit un bloc ou une de ses lignes, ou vient seule après lui. Elle ne s'affiche pas.
QStringList prendreAncres(QVector<Morceau> &t)
{
    static const QRegularExpression ancre(QStringLiteral("(?:\\A|\\s+)\\^([A-Za-z0-9_-]+)\\s*\\z")),
        plutotUnMot(QStringLiteral("\\A[A-Za-z][A-Za-z0-9_-]+\\z")); // au milieu d'un bloc, « 10 ^2 » reste du texte
    QStringList r;
    for (qsizetype i = t.size() - 1; i >= 0; --i) {
        const bool fin = i == t.size() - 1;
        if ((!fin && t[i + 1].genre != Morceau::Saut) || t[i].genre != Morceau::Texte || t[i].style & Morceau::Code || !t[i].lien.isEmpty())
            continue;
        const auto m = ancre.match(t[i].texte);
        if (!m.hasMatch() || (!fin && !plutotUnMot.match(m.captured(1)).hasMatch()))
            continue;
        if (t[i].texte[m.capturedStart()] == u'^' && i > 0 && t[i - 1].genre != Morceau::Saut) // « x**2**^3 »
            continue;
        r.prepend(m.captured(1));
        t[i].texte.truncate(m.capturedStart());
        if (t[i].texte.isEmpty())
            t.removeAt(i);
        while (!t.isEmpty() && t.last().genre == Morceau::Saut)
            t.removeLast();
        i = std::min(i, t.size());
    }
    return r;
}

void completer(Noeud &n)
{
    if (n.genre == Noeud::Citation)
        reconnaitreAppel(n);
    for (Noeud &e : n.enfants)
        completer(e);
    if (n.genre == Noeud::Table && n.enfants.size() > 2) { // juste sous le tableau, elle est lue comme une rangée
        auto &c = n.enfants.last().enfants;
        const bool seule = std::all_of(c.begin() + 1, c.end(), [](const Noeud &x) { return x.texte.isEmpty(); });
        if (auto t = c.first().texte; seule && t.size() == 1 && !(n.ancres = prendreAncres(t)).isEmpty()) {
            if (t.isEmpty())
                n.enfants.removeLast();
            else
                n.ancres.clear();
        }
    }
    if (n.genre == Noeud::Titre || n.genre == Noeud::Paragraphe || n.genre == Noeud::Appel)
        n.ancres = prendreAncres(n.texte);
    for (qsizetype i = 0; i < n.enfants.size(); ++i) {
        Noeud &e = n.enfants[i];
        if (e.genre != Noeud::Paragraphe || !e.texte.isEmpty())
            continue;
        if (i > 0)
            n.enfants[i - 1].ancres += e.ancres;
        if (i > 0 || e.ancres.isEmpty())
            n.enfants.removeAt(i--);
    }
}

void numeroter(Noeud &n, QVector<Feuille> &feuilles, QVector<int> &appels)
{
    if (n.aTexte()) {
        n.numero = int(feuilles.size());
        feuilles.append({&n, n.brut(), appels});
    }
    if (n.genre == Noeud::Appel)
        appels.append(n.numero);
    for (Noeud &e : n.enfants)
        numeroter(e, feuilles, appels);
    if (n.genre == Noeud::Appel)
        appels.removeLast();
}

int chercherAncre(const Noeud &n, const QString &id)
{
    if (n.ancres.contains(id, Qt::CaseInsensitive))
        return n.premiere();
    for (const Noeud &e : n.enfants)
        if (const int r = chercherAncre(e, id); r >= 0)
            return r;
    return -1;
}

// Comme Obsidian, qui ne garde pas la ponctuation des titres dans ses liens.
QString nomDeTitre(const QString &t)
{
    static const QRegularExpression ignores(QStringLiteral("[#^|:%\\[\\]\\\\\\s\\x{FFFC}]+"));
    return QString(t).replace(ignores, QStringLiteral(" ")).trimmed().toCaseFolded().normalized(QString::NormalizationForm_C);
}

// Comme les sites qui affichent du markdown : « #mon-titre ».
QString nomDeSite(const QString &t)
{
    QString r;
    for (const QChar c : t.trimmed().toLower().normalized(QString::NormalizationForm_C))
        if (c.isLetterOrNumber() || c == u'-' || c == u'_')
            r += c;
        else if (c.isSpace())
            r += u'-';
    return r;
}
} // namespace

bool Noeud::aTexte() const
{
    return genre == Titre || genre == Paragraphe || genre == Appel || genre == Code || genre == Filet || genre == Cellule;
}

int Noeud::premiere() const
{
    if (numero >= 0)
        return numero;
    for (const Noeud &e : enfants)
        if (const int r = e.premiere(); r >= 0)
            return r;
    return -1;
}

QString Noeud::brut() const
{
    QString r;
    for (const Morceau &m : texte)
        r += m.genre == Morceau::Texte ? QString(m.texte).replace(u'\n', QChar::LineSeparator)
             : m.genre == Morceau::Saut ? QString(QChar::LineSeparator)
                                        : QString(QChar::ObjectReplacementCharacter);
    return r;
}

int Document::titre(const QString &nom) const
{
    // « Partie#Détail » : le titre « Détail » qui vient après « Partie ».
    const QStringList noms = nom.split(u'#', Qt::SkipEmptyParts);
    int trouve = -1;
    for (const QString &x : noms) {
        const QString a = nomDeTitre(x), b = nomDeSite(x);
        int ici = -1;
        for (int i = trouve + 1; i < feuilles.size() && ici < 0; ++i)
            if (feuilles[i].noeud->genre == Noeud::Titre && nomDeTitre(feuilles[i].texte) == a)
                ici = i;
        for (int i = trouve + 1; i < feuilles.size() && ici < 0; ++i)
            if (feuilles[i].noeud->genre == Noeud::Titre && !b.isEmpty() && nomDeSite(feuilles[i].texte) == b)
                ici = i;
        if (ici < 0)
            return -1;
        trouve = ici;
    }
    return trouve;
}

int Document::bloc(const QString &id) const { return id.isEmpty() ? -1 : chercherAncre(racine, id); }

QStringList Document::images() const
{
    QStringList r;
    for (const Feuille &f : feuilles)
        for (const Morceau &m : f.noeud->texte)
            if (m.genre == Morceau::Image && !r.contains(m.image))
                r << m.image;
    return r;
}

QVector<int> Document::correspondance(const Document &ancien, const Document &nouveau)
{
    const auto &a = ancien.feuilles, &b = nouveau.feuilles;
    const int na = int(a.size()), nb = int(b.size());
    QVector<int> r(na, nb ? nb - 1 : 0);
    const auto meme = [&](int i, int j) { return a[i].noeud->genre == b[j].noeud->genre && a[i].texte == b[j].texte; };
    int debut = 0, fin = 0; // parties inchangées, en tête et en queue
    while (debut < na && debut < nb && meme(debut, debut)) {
        r[debut] = debut;
        ++debut;
    }
    while (fin < na - debut && fin < nb - debut && meme(na - 1 - fin, nb - 1 - fin)) {
        r[na - 1 - fin] = nb - 1 - fin;
        ++fin;
    }
    // Entre les deux : le même texte, au plus près de sa place attendue ; sinon cette place.
    QMultiHash<QString, int> places;
    for (int j = debut; j < nb - fin; ++j)
        places.insert(b[j].texte, j);
    const int la = na - fin - debut, lb = nb - fin - debut;
    for (int i = debut; i < na - fin; ++i) {
        const int attendu = lb ? debut + int(qint64(i - debut) * lb / la) : std::min(debut, std::max(0, nb - 1));
        int mieux = attendu, ecart = -1;
        for (auto [p, f] = places.equal_range(a[i].texte); p != f; ++p)
            if (const int e = std::abs(*p - attendu); ecart < 0 || e < ecart) {
                ecart = e;
                mieux = *p;
            }
        r[i] = mieux;
    }
    return r;
}

std::shared_ptr<const Document> lire(const QString &source)
{
    Lecteur l;
    l.source = preparer(source);
    const QByteArray utf8 = l.source.texte.toUtf8();
    MD_PARSER p{};
    p.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS | MD_FLAG_PERMISSIVEAUTOLINKS;
    p.enter_block = [](MD_BLOCKTYPE t, void *d, void *u) { return static_cast<Lecteur *>(u)->bloc(t, d); };
    p.leave_block = [](MD_BLOCKTYPE t, void *, void *u) { return static_cast<Lecteur *>(u)->finBloc(t); };
    p.enter_span = [](MD_SPANTYPE t, void *d, void *u) { return static_cast<Lecteur *>(u)->portion(t, d, true); };
    p.leave_span = [](MD_SPANTYPE t, void *d, void *u) { return static_cast<Lecteur *>(u)->portion(t, d, false); };
    p.text = [](MD_TEXTTYPE t, const MD_CHAR *s, MD_SIZE n, void *u) { return static_cast<Lecteur *>(u)->texteLu(t, QString::fromUtf8(s, n)); };
    md_parse(utf8.constData(), MD_SIZE(utf8.size()), &p, &l);

    auto r = std::make_shared<Document>();
    r->source = source;
    r->racine = std::move(l.racine);
    completer(r->racine);
    QVector<int> appels;
    numeroter(r->racine, r->feuilles, appels); // plus rien ne bouge ensuite : les pointeurs restent bons
    return r;
}

QString decoder(const QByteArray &contenu)
{
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString r = utf8(contenu);
    return utf8.hasError() ? QString::fromLatin1(contenu) : r;
}

bool estAdresse(const QString &cible)
{
    static const QRegularExpression web(QStringLiteral("\\A(?:https?|ftp|mailto):"), QRegularExpression::CaseInsensitiveOption);
    return web.match(cible).hasMatch();
}

bool estImage(const QString &nom)
{
    static const QSet<QString> types{"png", "jpg", "jpeg", "gif", "webp", "svg", "bmp", "avif"};
    return types.contains(nom.section(u'.', -1).toLower()) && nom.contains(u'.');
}
} // namespace Markdown
