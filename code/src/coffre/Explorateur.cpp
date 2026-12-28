#include "Explorateur.h"
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <algorithm>
#include <utility>

namespace {
constexpr int PERIODE = 100; // ms entre deux envois à l'interface
constexpr int MAX_REPERES = 200; // par sous-dossier sans document
constexpr auto TOUT = QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot; // sans QDir::Hidden

bool contientTout(const QString &cle, const QStringList &mots)
{
    return std::all_of(mots.begin(), mots.end(), [&](const QString &m) { return cle.contains(m); });
}
} // namespace

Entree::Genre Entree::genreDe(const QString &suffixe)
{
    const QString s = suffixe.toLower();
    if (s == u"pdf")
        return Pdf;
    if (s == u"md" || s == u"markdown")
        return Markdown;
    if (s == u"epub")
        return Epub;
    if (s == u"djvu" || s == u"djv")
        return Djvu;
    return Autre;
}

Entree Entree::de(const QFileInfo &f)
{
    Entree e;
    e.chemin = f.filePath();
    if (f.isDir()) {
        e.genre = Dossier;
        e.nom = f.fileName();
    } else {
        e.genre = genreDe(f.suffix());
        e.nom = f.completeBaseName();
        e.type = e.genre == Markdown ? QStringLiteral("MD") : e.genre == Djvu ? QStringLiteral("DJVU") : f.suffix().toUpper();
    }
    e.modifie = f.lastModified().toMSecsSinceEpoch();
    e.taille = f.isDir() ? 0 : f.size();
    return e;
}

QString Explorateur::normaliser(const QString &texte)
{
    QString r;
    for (const QChar c : texte.normalized(QString::NormalizationForm_KD))
        if (!c.isMark())
            r += c;
    return r.toCaseFolded();
}

Explorateur::Explorateur(QObject *parent) : QThread(parent)
{
    qRegisterMetaType<QVector<Entree>>();
    qRegisterMetaType<Explorateur::Etat>();
    qRegisterMetaType<Inventaire>();
    qRegisterMetaType<Releve>();
    m_listes.setMaxThreadCount(4);
    m_listes.setThreadPriority(QThread::LowPriority);
    start(QThread::LowPriority);
}

Explorateur::~Explorateur()
{
    *m_jeton = true;
    m_listes.clear();
    m_listes.waitForDone();
    {
        QMutexLocker l(&m_verrou);
        m_fin = true;
    }
    m_reveil.wakeAll();
    wait();
}

void Explorateur::lister(int numero, const QString &racine, const QString &dossier, bool tout, const Sondes &connues)
{
    m_listes.start([this, l = Liste{numero, racine, dossier, tout, connues}, jeton = m_jeton] { faireListe(l, *jeton); });
}

void Explorateur::situer(const QString &racine)
{
    m_listes.start([this, racine, jeton = m_jeton] {
        const Repere ici = Repere::de(racine);
        Repere ancetre;
        for (QString d = racine; !ancetre.inode && d.size() > 1;)
            ancetre = Repere::de(d = QFileInfo(d).path());
        if (!*jeton)
            emit situe(racine, ici, ancetre);
    });
}

void Explorateur::chercher(int numero, const QString &texte, const QStringList &racines, bool tout, bool relire)
{
    QMutexLocker l(&m_verrou);
    // Une relecture demandée mais pas encore commencée ne doit pas se perdre.
    m_demande = {numero, texte, racines, tout, relire || (m_nouvelle && m_demande.relire)};
    m_nouvelle = true;
    m_urgent = true;
    m_reveil.wakeAll();
}

void Explorateur::abandonner()
{
    *m_jeton = true;
    m_listes.clear();
    m_jeton = std::make_shared<std::atomic_bool>(false);
    QMutexLocker l(&m_verrou);
    m_demande = {};
    m_nouvelle = true;
    m_urgent = true;
    m_reveil.wakeAll();
}

void Explorateur::parcourir(std::deque<Lieu> dossiers, QSet<QString> vus, const std::atomic_bool &stop,
                            const std::function<bool(const QFileInfo &, const QString &)> &visiter, QVector<Repere> *visites)
{
    std::deque<Lieu> liens; // en dernier : le vrai chemin l'emporte
    while (!(dossiers.empty() && liens.empty()) && !stop) {
        auto &file = dossiers.empty() ? liens : dossiers;
        const Lieu d = file.front();
        file.pop_front();
        if (d.reel.isEmpty() || vus.contains(d.reel))
            continue;
        vus.insert(d.reel);
        if (visites)
            visites->append(Repere::de(d.chemin));
        QDirIterator i(d.chemin, TOUT);
        while (i.hasNext() && !stop) {
            i.next();
            const QFileInfo f = i.fileInfo();
            const QString reel = f.isSymLink() ? f.canonicalFilePath() : d.reel + u'/' + f.fileName();
            if (f.isDir())
                (f.isSymLink() ? liens : dossiers).push_back({f.filePath(), reel});
            else if (f.exists() && !visiter(f, reel))
                return;
        }
    }
}

QString Explorateur::nomSimple(const QString &nom) { return nom.normalized(QString::NormalizationForm_C).toCaseFolded(); }

QHash<QString, QStringList> Explorateur::reperer(const QStringList &racines, const QSet<QString> &noms, const std::atomic_bool &stop)
{
    QHash<QString, QStringList> r;
    std::deque<Lieu> depart;
    for (const QString &d : racines)
        depart.push_back({d, QFileInfo(d).canonicalFilePath()});
    QSet<QString> vus;
    parcourir(std::move(depart), {}, stop, [&](const QFileInfo &f, const QString &reel) {
        if (const QString n = nomSimple(f.fileName()); noms.contains(n) && !vus.contains(reel)) {
            vus.insert(reel);
            r[n] << f.filePath();
        }
        return true;
    });
    for (QStringList &l : r)
        l.sort();
    return r;
}

// Cherche un PDF, un markdown, un EPUB ou un DjVu quelque part sous ce dossier.
Sonde Explorateur::sonder(const Lieu &depart, QSet<QString> vus, const std::atomic_bool &stop)
{
    Sonde s;
    QString lieu;
    parcourir({depart}, std::move(vus), stop, [&](const QFileInfo &f, const QString &) {
        s.documents = Entree::genreDe(f.suffix()) != Entree::Autre;
        if (s.documents)
            lieu = f.path();
        return !s.documents;
    }, &s.reperes);
    if (s.documents)
        s.reperes.removeIf([&](const Repere &r) { return lieu != r.chemin && !lieu.startsWith(r.chemin + u'/'); });
    else if (s.reperes.size() > MAX_REPERES)
        s.reperes.resize(MAX_REPERES);
    return s;
}

void Explorateur::inventorier(int numero, const QStringList &racines)
{
    m_listes.start([this, numero, racines, jeton = m_jeton] {
        const Inventaire r = documents(racines, *jeton);
        if (!*jeton)
            emit inventaire(numero, r);
    });
}

Inventaire Explorateur::documents(const QStringList &racines, const std::atomic_bool &stop)
{
    Inventaire r;
    std::deque<Lieu> depart;
    for (const QString &d : racines) {
        const QFileInfo f(d);
        if (f.isDir())
            depart.push_back({d, f.canonicalFilePath()});
        else
            r.absents << d;
    }
    QSet<QString> vus;
    parcourir(std::move(depart), {}, stop, [&](const QFileInfo &f, const QString &reel) {
        if (Entree::genreDe(f.suffix()) != Entree::Autre && !vus.contains(reel)) {
            vus.insert(reel);
            r.documents.insert(f.filePath(), {f.size(), f.lastModified().toMSecsSinceEpoch()});
        }
        return true;
    });
    return r;
}

Changements Changements::entre(const Inventaire &avant, const Inventaire &apres)
{
    Changements c;
    for (const QString &d : apres.absents)
        if (!avant.absents.contains(d))
            c.absents << d;
    for (auto i = apres.documents.begin(); i != apres.documents.end(); ++i)
        if (!avant.documents.contains(i.key()))
            c.ajoutes << i.key();
    c.ajoutes.sort();
    for (auto i = avant.documents.begin(); i != avant.documents.end(); ++i)
        if (!apres.documents.contains(i.key()))
            c.disparus << i.key();
    c.disparus.sort();
    // Déplacé : même nom, même taille et même date, à un autre endroit.
    const auto signature = [](const QString &chemin, const Inventaire::Trace &t) {
        return QStringLiteral("%1/%2/%3").arg(t.taille).arg(t.modifie).arg(QFileInfo(chemin).fileName());
    };
    QMultiHash<QString, QString> nouveaux;
    for (const QString &n : std::as_const(c.ajoutes))
        nouveaux.insert(signature(n, apres.documents[n]), n);
    for (const QString &a : QStringList(c.disparus)) {
        const auto i = nouveaux.find(signature(a, avant.documents[a]));
        if (i == nouveaux.end())
            continue;
        c.deplaces.append({a, *i});
        c.disparus.removeOne(a);
        c.ajoutes.removeOne(*i);
        nouveaux.erase(i);
    }
    return c;
}

void Explorateur::faireListe(const Liste &l, const std::atomic_bool &stop)
{
    Releve releve;
    releve.ici = Repere::de(l.dossier); // avant de lire : ce qui change ensuite se verra
    const QFileInfo ici(l.dossier);
    if (!ici.isDir()) {
        emit contenu(l.numero, l.racine, l.dossier, {}, Introuvable, releve);
        return;
    }
    if (!ici.isReadable() || !ici.isExecutable()) {
        emit contenu(l.numero, l.racine, l.dossier, {}, Illisible, releve);
        return;
    }
    // Vrais chemins des dossiers traversés depuis la racine : un lien vers
    // l'un d'eux formerait une boucle.
    QSet<QString> chaine;
    for (QString d = l.dossier;; d = QFileInfo(d).path()) {
        chaine.insert(QFileInfo(d).canonicalFilePath());
        if (d == l.racine || d.size() <= l.racine.size())
            break;
    }
    const QString reelIci = ici.canonicalFilePath();

    QVector<Entree> r;
    QVector<Lieu> dossiers;
    QVector<Entree> descriptions;
    QDirIterator i(l.dossier, TOUT);
    while (i.hasNext() && !stop) {
        i.next();
        const QFileInfo f = i.fileInfo();
        if (f.isDir()) {
            const QString reel = f.isSymLink() ? f.canonicalFilePath() : reelIci + u'/' + f.fileName();
            if (chaine.contains(reel))
                continue;
            if (l.tout) {
                r << Entree::de(f);
            } else {
                dossiers << Lieu{f.filePath(), reel};
                descriptions << Entree::de(f);
            }
        } else if (f.exists()) {
            const Entree e = Entree::de(f);
            if (l.tout || e.genre != Entree::Autre)
                r << e;
        }
    }
    QElapsedTimer depuis;
    depuis.start();
    for (int k = 0; k < dossiers.size() && !stop; ++k) {
        const QString &chemin = dossiers[k].chemin;
        const auto connue = l.connues.constFind(chemin);
        const bool valable = connue != l.connues.constEnd() && !connue->reperes.isEmpty() && connue->reperes.first().memeDossier(Repere::de(chemin));
        const Sonde s = valable ? *connue : sonder(dossiers[k], chaine, stop);
        if (s.documents)
            r << descriptions[k];
        releve.sondes.insert(chemin, s);
        if (!stop && depuis.elapsed() > PERIODE && k + 1 < dossiers.size()) {
            emit contenu(l.numero, l.racine, l.dossier, r, Partiel, {});
            depuis.restart();
        }
    }
    if (!stop)
        emit contenu(l.numero, l.racine, l.dossier, r, Complet, releve);
}

// Parcourt des dossiers jusqu'à la fin, une interruption ou la période écoulée.
void Explorateur::avancerIndex()
{
    QElapsedTimer depuis;
    depuis.start();
    QVector<Entree> nouveaux;
    while (!m_index.complet() && !m_fin && !m_urgent && depuis.elapsed() < PERIODE) {
        auto &file = m_index.dossiers.empty() ? m_index.liens : m_index.dossiers;
        const Lieu d = file.front();
        file.pop_front();
        if (d.reel.isEmpty() || m_index.dossiersVus.contains(d.reel))
            continue;
        m_index.dossiersVus.insert(d.reel);
        QDirIterator i(d.chemin, TOUT);
        while (i.hasNext() && !m_fin) {
            i.next();
            const QFileInfo f = i.fileInfo();
            const QString reel = f.isSymLink() ? f.canonicalFilePath() : d.reel + u'/' + f.fileName();
            if (f.isDir()) {
                (f.isSymLink() ? m_index.liens : m_index.dossiers).push_back({f.filePath(), reel});
                continue;
            }
            if (!m_index.tout && Entree::genreDe(f.suffix()) == Entree::Autre)
                continue;
            if (!f.exists() || m_index.fichiersVus.contains(reel))
                continue;
            m_index.fichiersVus.insert(reel);
            const Entree e = Entree::de(f);
            const QString cle = normaliser(f.fileName());
            m_index.entrees.append({e, cle});
            if (contientTout(cle, m_mots))
                nouveaux << e;
        }
    }
    if (!nouveaux.isEmpty() || m_index.complet())
        emit resultats(m_numero, nouveaux, m_index.complet());
}

void Explorateur::run()
{
    for (;;) {
        Demande demande;
        bool nouvelle = false;
        {
            QMutexLocker l(&m_verrou);
            while (!m_fin && !m_nouvelle && (m_mots.isEmpty() || m_index.complet()))
                m_reveil.wait(&m_verrou);
            if (m_fin)
                return;
            nouvelle = std::exchange(m_nouvelle, false);
            demande = m_demande;
            m_urgent = false;
        }
        if (nouvelle) {
            m_numero = demande.numero;
            m_mots = normaliser(demande.texte).split(u' ', Qt::SkipEmptyParts);
            if (m_mots.isEmpty())
                continue;
            if (demande.relire || !m_index.commence || m_index.racines != demande.racines || m_index.tout != demande.tout) {
                m_index = {};
                m_index.racines = demande.racines;
                m_index.tout = demande.tout;
                m_index.commence = true;
                for (const QString &r : demande.racines)
                    m_index.dossiers.push_back({r, QFileInfo(r).canonicalFilePath()});
            }
            QVector<Entree> trouves;
            for (const auto &[e, cle] : std::as_const(m_index.entrees))
                if (contientTout(cle, m_mots))
                    trouves << e;
            emit resultats(m_numero, trouves, m_index.complet());
        } else {
            avancerIndex();
        }
    }
}
