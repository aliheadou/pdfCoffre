#include "Textes.h"
#include "coffre/Coffre.h"
#include "markdown/DocumentMd.h"
#include "pdf/PdfTravail.h"
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <poppler-qt6.h>
#include <utility>

namespace {
constexpr int PERIODE = 1500;   // ms entre deux réponses pendant la lecture
constexpr int AVANT = 28, EXTRAIT = 150; // caractères : avant le mot trouvé, et en tout
constexpr int PEU = 20;         // caractères : une page qui en a moins n'a pas vraiment de texte
constexpr qint64 MARKDOWN_MAX = 20 * 1024 * 1024;

// Lus en ce moment, par n'importe quelle fenêtre.
QMutex s_verrou;
QWaitCondition s_libere;
QSet<QString> s_enLecture;

// Dans l'ordre de lecture, une ligne du PDF par ligne.
QString texteDe(const Poppler::Page &page)
{
    QString s;
    const auto mots = page.textList();
    for (size_t i = 0; i < mots.size(); ++i) {
        s += mots[i]->text();
        if (i + 1 == mots.size())
            break;
        const QRectF a = mots[i]->boundingBox(), b = mots[i + 1]->boundingBox();
        if (std::abs(a.center().y() - b.center().y()) > std::min(a.height(), b.height()) / 2)
            s += u'\n';
        else if (mots[i]->hasSpaceAfter())
            s += u' ';
    }
    return s;
}
} // namespace

Textes::Textes(QObject *parent) : QThread(parent)
{
    qRegisterMetaType<ResultatsTextes>();
    qRegisterMetaType<QVector<Passage>>();
    PdfTravail::preparerPoppler();
    m_lecteurs.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2, 1, 4));
    m_lecteurs.setThreadPriority(QThread::LowestPriority);
}

Textes::~Textes()
{
    *m_jeton = true;
    m_lecteurs.clear();
    {
        QMutexLocker l(&m_verrou);
        m_fin = m_urgent = true;
    }
    m_reveil.wakeAll();
    wait();
    m_lecteurs.waitForDone();
}

void Textes::definirRacines(const QStringList &racines)
{
    *m_jeton = true;
    m_lecteurs.clear();
    QMutexLocker l(&m_verrou);
    m_jeton = std::make_shared<std::atomic_bool>(false);
    m_racines = racines;
    m_demande = {};
    m_suites.clear();
    m_nouvelle = m_change = false;
    m_lus = m_total = 0;
}

void Textes::chercher(int numero, const QString &texte, bool relire)
{
    QMutexLocker l(&m_verrou);
    m_demande = {numero, texte, relire || (m_nouvelle && m_demande.relire)};
    m_suites.clear();
    m_nouvelle = m_urgent = true;
    if (!isRunning())
        start(QThread::LowPriority);
    m_reveil.wakeAll();
}

void Textes::demanderSuite(int numero, const QString &fichier, int debut)
{
    QMutexLocker l(&m_verrou);
    m_suites.push_back({numero, fichier, debut});
    m_reveil.wakeAll();
}

void Textes::run()
{
    m_base = std::make_unique<BaseTextes>();
    m_ecrivain = std::make_unique<BaseTextes>();
    QElapsedTimer depuis; // la dernière réponse
    depuis.start();
    for (;;) {
        std::optional<Demande> demande;
        std::optional<Suite> suivante;
        QStringList racines;
        Jeton jeton;
        {
            QMutexLocker l(&m_verrou);
            while (!m_fin && !m_nouvelle && m_suites.empty()) {
                const qint64 reste = PERIODE - depuis.elapsed();
                if (m_change && !m_termes.isEmpty() && (reste <= 0 || m_lus == m_total))
                    break;
                m_reveil.wait(&m_verrou, m_change && !m_termes.isEmpty() ? QDeadlineTimer(reste) : QDeadlineTimer(QDeadlineTimer::Forever));
            }
            if (m_fin)
                break;
            if (std::exchange(m_nouvelle, false)) {
                demande = m_demande;
                m_urgent = false;
                racines = m_racines;
                jeton = m_jeton;
            } else if (!m_suites.empty()) {
                suivante = m_suites.front();
                m_suites.pop_front();
            }
            if (!suivante)
                m_change = false;
        }
        if (!m_base->ouverte() || !m_ecrivain->ouverte()) {
            if (demande) {
                ResultatsTextes r;
                r.echec = true;
                emit resultats(demande->numero, r);
            }
            continue;
        }
        if (suivante) {
            repondre(*suivante);
            continue;
        }
        if (demande) {
            m_numero = demande->numero;
            m_termes = BaseTextes::termes(demande->texte);
            if (demande->relire)
                preparer(racines, jeton);
        }
        repondre();
        depuis.restart();
    }
    m_base.reset();
}

// Compare les dossiers à ce qui est gardé : lit ce qui est nouveau ou a changé,
// et oublie ce qui n'existe plus ou n'est plus dans aucun coffre.
void Textes::preparer(const QStringList &racines, const Jeton &jeton)
{
    const Inventaire inventaire = Explorateur::documents(racines, *jeton);
    if (*jeton)
        return;
    m_fichiers.clear();
    m_trouves.clear();
    for (auto i = inventaire.documents.begin(); i != inventaire.documents.end(); ++i) {
        const QFileInfo f(i.key());
        const auto genre = Entree::genreDe(f.suffix());
        if (genre == Entree::Pdf || genre == Entree::Markdown)
            if (const QString reel = f.canonicalFilePath(); !reel.isEmpty())
                m_fichiers.insert(reel, {Entree::de(f), reel});
    }

    const auto connus = m_base->fichiers();
    QVector<qint64> perdus;
    const auto dans = [](const QString &chemin, const QStringList &dossiers) {
        return std::any_of(dossiers.begin(), dossiers.end(), [&](const QString &d) { return chemin.startsWith(d + u'/'); });
    };
    QStringList ici, tous; // vrais chemins des dossiers : de ce coffre, s'ils sont présents ; de tous les coffres
    bool absents = false;
    for (const QString &r : racines)
        if (const QString c = QFileInfo(r).canonicalFilePath(); !c.isEmpty())
            ici << c;
    for (const Coffre &c : Coffres::lister())
        for (const QString &r : c.dossiers) {
            const QString reel = QFileInfo(r).canonicalFilePath();
            absents = absents || reel.isEmpty(); // un disque débranché, peut-être : ses fichiers sont gardés
            tous << (reel.isEmpty() ? r : reel);
        }
    for (auto i = connus.begin(); i != connus.end(); ++i)
        if (!m_fichiers.contains(i.key()) && (dans(i.key(), ici) ? !QFileInfo::exists(i.key()) : !absents && !dans(i.key(), tous)))
            perdus << i->id;
    m_ecrivain->retirer(perdus);

    QVector<Fichier> aLire;
    for (const Fichier &f : std::as_const(m_fichiers))
        if (const auto c = connus.constFind(f.reel); c == connus.constEnd() || c->aLire(f.entree.taille, f.entree.modifie))
            aLire << f;
    // Les plus petits d'abord : beaucoup de fichiers sont vite prêts.
    std::sort(aLire.begin(), aLire.end(), [](const Fichier &a, const Fichier &b) { return a.entree.taille < b.entree.taille; });
    {
        QMutexLocker l(&m_verrou);
        if (*jeton)
            return;
        m_lecteurs.clear(); // d'une demande précédente : ils sont de nouveau dans la liste
        ++m_serie;
        m_lus = 0;
        m_total = int(aLire.size());
        for (const Fichier &f : std::as_const(aLire))
            m_lecteurs.start([this, f, jeton, serie = m_serie] { lireFichier(f, jeton, serie); });
        emit avancement(0, m_total);
    }
}

void Textes::lireFichier(const Fichier &f, const Jeton &jeton, int serie)
{
    {
        QMutexLocker l(&s_verrou);
        while (!*jeton && s_enLecture.contains(f.reel)) // par une autre fenêtre, ou une demande précédente
            s_libere.wait(&s_verrou, 200);
        if (*jeton)
            return;
        s_enLecture.insert(f.reel);
    }
    const qint64 taille = f.entree.taille, modifie = f.entree.modifie;
    if (!m_ecrivain->aJour(f.reel, taille, modifie)) {
        m_ecrivain->commencer(f.reel, taille, modifie);
        QVector<BaseTextes::Page> pages;
        const auto etat = lire(f.entree.chemin, pages, *jeton);
        if (*jeton || !m_ecrivain->enregistrer(f.reel, taille, modifie, etat, pages))
            m_ecrivain->renoncer(f.reel);
    }
    {
        QMutexLocker l(&s_verrou);
        s_enLecture.remove(f.reel);
        s_libere.wakeAll();
    }
    QMutexLocker l(&m_verrou);
    if (*jeton)
        return;
    m_change = true;
    if (serie == m_serie)
        emit avancement(++m_lus, m_total);
    m_reveil.wakeAll();
}

BaseTextes::Etat Textes::lire(const QString &fichier, QVector<BaseTextes::Page> &pages, const std::atomic_bool &stop)
{
    if (Entree::genreDe(QFileInfo(fichier).suffix()) == Entree::Markdown) {
        QFile f(fichier);
        if (f.size() > MARKDOWN_MAX || !f.open(QIODevice::ReadOnly))
            return BaseTextes::Illisible;
        const auto d = Markdown::lire(Markdown::decoder(f.readAll()));
        for (int i = 0; i < d->feuilles.size(); ++i) {
            const Markdown::Feuille &x = d->feuilles[i];
            const bool titre = x.noeud->genre == Markdown::Noeud::Titre;
            if (titre || pages.isEmpty())
                pages.append({i, titre ? x.texte : QString(), {}});
            pages.last().texte += x.texte + u'\n';
        }
        return BaseTextes::Lu;
    }
    const auto doc = Poppler::Document::load(fichier);
    if (!doc)
        return BaseTextes::Illisible;
    if (doc->isLocked())
        return BaseTextes::Protege;
    const int n = doc->numPages();
    int ecrites = 0;
    for (int i = 0; i < n && !stop; ++i) {
        const auto p = doc->page(i);
        if (!p)
            continue;
        const QString t = texteDe(*p);
        ecrites += t.size() >= PEU;
        const QString numero = p->label();
        pages.append({i, numero.isEmpty() ? QString::number(i + 1) : numero, t});
    }
    return n < 1 ? BaseTextes::Illisible : ecrites * 10 < n || ecrites == 0 ? BaseTextes::SansTexte : BaseTextes::Lu;
}

void Textes::repondre()
{
    const auto connus = m_base->fichiers();
    QHash<qint64, const Fichier *> parNumero;
    ResultatsTextes r;
    for (const Fichier &f : std::as_const(m_fichiers)) {
        const auto c = connus.constFind(f.reel);
        if (c == connus.constEnd())
            continue;
        parNumero.insert(c->id, &f);
        if (c->ecarte())
            r.ecartes.append({f.entree, c->etat});
    }
    m_trouves.clear();
    m_base->chercher(m_termes, [&](qint64 fichier, int page) {
        if (const Fichier *f = parNumero.value(fichier)) {
            auto &t = m_trouves[f->entree.chemin];
            t.first = fichier;
            t.second << page;
            ++r.passages;
        }
        return !m_urgent;
    });
    if (m_urgent)
        return;
    r.fichiers = int(m_trouves.size());
    for (const Fichier &f : std::as_const(m_fichiers))
        if (const auto t = m_trouves.constFind(f.entree.chemin); t != m_trouves.constEnd())
            r.trouves.append({f.entree, int(t->second.size()), {}});
    std::sort(r.trouves.begin(), r.trouves.end(), [](const FichierTrouve &a, const FichierTrouve &b) {
        const int c = a.total != b.total ? b.total - a.total : QString::localeAwareCompare(a.fichier.nom, b.fichier.nom);
        return c != 0 ? c < 0 : a.fichier.chemin < b.fichier.chemin;
    });
    std::sort(r.ecartes.begin(), r.ecartes.end(), [](const auto &a, const auto &b) { return QString::localeAwareCompare(a.first.nom, b.first.nom) < 0; });
    if (r.trouves.size() > FICHIERS)
        r.trouves.resize(FICHIERS);
    for (FichierTrouve &f : r.trouves) {
        const auto &[id, pages] = m_trouves[f.fichier.chemin];
        for (int i = 0; i < std::min<int>(PREMIERS, int(pages.size())) && !m_urgent; ++i)
            f.passages << composer(m_base->page(id, pages[i]), m_termes);
    }
    if (!m_urgent)
        emit resultats(m_numero, r);
}

void Textes::repondre(const Suite &s)
{
    const auto t = m_trouves.constFind(s.fichier);
    if (s.numero != m_numero || t == m_trouves.constEnd())
        return;
    QVector<Passage> p;
    for (int i = s.debut; i < std::min<int>(s.debut + SUITE, int(t->second.size())); ++i)
        p << composer(m_base->page(t->first, t->second[i]), m_termes);
    emit suite(s.numero, s.fichier, s.debut, p);
}

Passage Textes::composer(const BaseTextes::Page &page, const QStringList &termes)
{
    Passage p{page.numero, page.titre, {}, {}, termes};
    const QString &t = page.texte;
    QVector<int> places;
    const QString simple = BaseTextes::simplifier(t, &places);
    places.append(int(t.size()));

    struct Zone { int debut, fin, terme; };
    QVector<Zone> zones;
    const auto ajouter = [&](const QString &terme, int n) {
        for (const auto &[debut, longueur] : BaseTextes::trouver(simple, terme))
            zones.append({places[debut], places[debut + longueur - 1] + 1, n});
    };
    // L'expression entière, si elle y est ; sinon, chacun de ses mots.
    if (termes.size() > 1) {
        const QString expression = termes.join(u' ');
        ajouter(expression, 0);
        if (!zones.isEmpty())
            p.termes = {expression};
    }
    if (zones.isEmpty())
        for (int n = 0; n < termes.size(); ++n)
            ajouter(termes[n], n);
    std::sort(zones.begin(), zones.end(), [](const Zone &a, const Zone &b) { return a.debut < b.debut; });

    // À partir du mot qui en réunit le plus de différents autour de lui.
    int depart = 0, mieux = 0;
    for (int i = 0; i < zones.size(); ++i) {
        QSet<int> vus;
        for (int k = i; k < zones.size() && zones[k].fin - zones[i].debut < EXTRAIT - AVANT; ++k)
            vus.insert(zones[k].terme);
        if (vus.size() > mieux) {
            mieux = int(vus.size());
            depart = zones[i].debut;
        }
    }
    // Le titre d'une partie est déjà montré devant l'extrait.
    const QString titre = page.titre.simplified();
    const int corps = !titre.isEmpty() && t.startsWith(titre) ? int(titre.size()) + (t.size() > titre.size()) : 0;
    int debut = std::max(corps, depart - AVANT);
    if (debut > corps)
        if (const qsizetype e = t.indexOf(u' ', debut); e >= 0 && e < depart)
            debut = int(e) + 1;
    int fin = std::min(int(t.size()), debut + EXTRAIT);
    if (fin < t.size())
        if (const qsizetype e = t.lastIndexOf(u' ', fin); e > debut + EXTRAIT / 2)
            fin = int(e);
    const QString points = QStringLiteral("…");
    p.extrait = (debut > corps ? points : QString()) + t.mid(debut, fin - debut) + (fin < t.size() ? points : QString());
    for (const Zone &z : std::as_const(zones))
        if (z.debut >= debut && z.fin <= fin)
            p.mots.append({z.debut - debut + (debut > corps), z.fin - z.debut});
    return p;
}
