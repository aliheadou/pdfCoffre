#include "BaseTextes.h"
#include "reglages/Fichier.h"
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QRegularExpression>
#include <sqlite3.h>

namespace {
constexpr int FORMAT = 1;          // à changer si le contenu de la base change : tout est relu
constexpr qint64 PAR_FICHIER = 1 << 20; // pages : les numéros de lignes de l'index disent le fichier et la page

// Une instruction, finie quand elle disparaît.
class Requete
{
public:
    Requete(sqlite3 *base, const char *sql) { sqlite3_prepare_v2(base, sql, -1, &m_r, nullptr); }
    ~Requete() { sqlite3_finalize(m_r); }
    Q_DISABLE_COPY_MOVE(Requete)
    Requete &avec(qint64 n) { return sqlite3_bind_int64(m_r, ++m_n, n), *this; }
    Requete &avec(const QString &t)
    {
        const QByteArray u = t.toUtf8();
        return sqlite3_bind_text(m_r, ++m_n, u.constData(), int(u.size()), SQLITE_TRANSIENT), *this;
    }
    Requete &avec(const QByteArray &o) { return sqlite3_bind_blob(m_r, ++m_n, o.constData(), int(o.size()), SQLITE_TRANSIENT), *this; }
    bool ligne() { return sqlite3_step(m_r) == SQLITE_ROW; }
    bool faire()
    {
        const bool fait = sqlite3_step(m_r) == SQLITE_DONE;
        sqlite3_reset(m_r);
        m_n = 0;
        return fait;
    }
    qint64 nombre(int i) const { return sqlite3_column_int64(m_r, i); }
    QString texte(int i) const { return QString::fromUtf8(reinterpret_cast<const char *>(sqlite3_column_text(m_r, i)), sqlite3_column_bytes(m_r, i)); }
    QByteArray octets(int i) const { return {static_cast<const char *>(sqlite3_column_blob(m_r, i)), sqlite3_column_bytes(m_r, i)}; }

private:
    sqlite3_stmt *m_r = nullptr;
    int m_n = 0;
};

QMutex &ecriture() // une à la fois, dans tout le programme
{
    static QMutex m;
    return m;
}
} // namespace

QString BaseTextes::chemin() { return Reglages::dossier() + QStringLiteral("/textes.sqlite"); }

BaseTextes::BaseTextes()
{
    QMutexLocker l(&ecriture());
    if (!ouvrir()) { // abîmée : elle peut être refaite
        sqlite3_close(std::exchange(m_base, nullptr));
        for (const char *fin : {"", "-wal", "-shm"})
            QFile::remove(chemin() + QLatin1String(fin));
        if (!ouvrir())
            sqlite3_close(std::exchange(m_base, nullptr));
    }
}

BaseTextes::~BaseTextes() { sqlite3_close(m_base); }

void BaseTextes::executer(const char *sql) { sqlite3_exec(m_base, sql, nullptr, nullptr, nullptr); }

bool BaseTextes::ouvrir()
{
    QDir().mkpath(Reglages::dossier());
    if (sqlite3_open_v2(QFile::encodeName(chemin()).constData(), &m_base, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr) != SQLITE_OK)
        return false;
    QFile::setPermissions(chemin(), QFile::ReadOwner | QFile::WriteOwner);
    sqlite3_busy_timeout(m_base, 10000);
    executer("PRAGMA auto_vacuum=INCREMENTAL; PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL");
    int format = -1;
    if (Requete r(m_base, "PRAGMA user_version"); r.ligne())
        format = int(r.nombre(0));
    if (format < 0)
        return false;
    if (format != FORMAT) {
        if (format != 0) // d'une autre version de l'application
            return false;
        executer("BEGIN IMMEDIATE;"
                 "CREATE TABLE IF NOT EXISTS fichiers(id INTEGER PRIMARY KEY, chemin TEXT UNIQUE NOT NULL, taille INTEGER, modifie INTEGER, etat INTEGER, essais INTEGER);"
                 "CREATE TABLE IF NOT EXISTS pages(id INTEGER PRIMARY KEY, titre TEXT, texte BLOB);"
                 "CREATE VIRTUAL TABLE IF NOT EXISTS mots USING fts5(texte, content='', contentless_delete=1, tokenize='unicode61 remove_diacritics 0');");
        executer(QByteArray("PRAGMA user_version=" + QByteArray::number(FORMAT) + "; COMMIT").constData());
    }
    return Requete(m_base, "SELECT count(*) FROM fichiers").ligne();
}

QHash<QString, BaseTextes::Fichier> BaseTextes::fichiers()
{
    QHash<QString, Fichier> f;
    for (Requete r(m_base, "SELECT id, chemin, taille, modifie, etat, essais FROM fichiers"); r.ligne();)
        f.insert(r.texte(1), {r.nombre(0), r.nombre(2), r.nombre(3), Etat(r.nombre(4)), int(r.nombre(5))});
    return f;
}

void BaseTextes::commencer(const QString &fichier, qint64 taille, qint64 modifie)
{
    QMutexLocker l(&ecriture());
    Requete(m_base, "INSERT INTO fichiers(chemin, taille, modifie, etat, essais) VALUES(?1, ?2, ?3, ?4, 1) ON CONFLICT(chemin) DO UPDATE"
                    " SET essais = CASE WHEN taille = ?2 AND modifie = ?3 THEN essais + 1 ELSE 1 END, taille = ?2, modifie = ?3, etat = ?4")
        .avec(fichier).avec(taille).avec(modifie).avec(qint64(Illisible)).faire();
}

bool BaseTextes::aJour(const QString &fichier, qint64 taille, qint64 modifie)
{
    QMutexLocker l(&ecriture());
    Requete r(m_base, "SELECT 1 FROM fichiers WHERE chemin = ? AND taille = ? AND modifie = ? AND essais = 0");
    return r.avec(fichier).avec(taille).avec(modifie).ligne();
}

void BaseTextes::renoncer(const QString &fichier)
{
    QMutexLocker l(&ecriture());
    Requete(m_base, "UPDATE fichiers SET taille = -1, essais = 0 WHERE chemin = ?").avec(fichier).faire();
}

bool BaseTextes::enregistrer(const QString &fichier, qint64 taille, qint64 modifie, Etat etat, const QVector<Page> &pages)
{
    QVector<QByteArray> textes; // préparés avant de prendre le verrou
    QStringList index;
    static const QRegularExpression COUPURE(QStringLiteral("(\\p{L}+)[-\\x{ad}\\x{2010}]\\n(\\p{Ll}\\p{L}*)"));
    for (const Page &p : pages) {
        // Un mot coupé en fin de ligne est réuni ; ses deux moitiés sont aussi
        // indexées, car le trait d'union était peut-être le sien.
        QString t = p.texte, moities;
        for (QChar &c : t) { // symboles propres à une police : sans signification ailleurs
            const auto g = c.category();
            if ((g == QChar::Other_Control && c != u'\n') || g == QChar::Other_PrivateUse || g == QChar::Other_NotAssigned
                || c == QChar::ReplacementCharacter || c == QChar::ObjectReplacementCharacter)
                c = u' ';
        }
        for (auto i = COUPURE.globalMatch(t); i.hasNext();) {
            const auto m = i.next();
            moities += u'\n' + m.captured(1) + u' ' + m.captured(2);
        }
        t.replace(COUPURE, QStringLiteral("\\1\\2"));
        t = t.simplified();
        textes << qCompress(t.toUtf8(), 6);
        index << simplifier(t + moities);
    }

    QMutexLocker l(&ecriture());
    executer("BEGIN IMMEDIATE");
    Requete(m_base, "INSERT INTO fichiers(chemin, taille, modifie, etat, essais) VALUES(?1, ?2, ?3, ?4, 0)"
                    " ON CONFLICT(chemin) DO UPDATE SET taille = ?2, modifie = ?3, etat = ?4, essais = 0")
        .avec(fichier).avec(taille).avec(modifie).avec(qint64(etat)).faire();
    qint64 id = 0;
    if (Requete r(m_base, "SELECT id FROM fichiers WHERE chemin = ?"); r.avec(fichier).ligne())
        id = r.nombre(0);
    bool bien = id > 0;
    const qint64 debut = id * PAR_FICHIER;
    for (const char *sql : {"DELETE FROM mots WHERE rowid >= ? AND rowid < ?", "DELETE FROM pages WHERE id >= ? AND id < ?"})
        bien = bien && Requete(m_base, sql).avec(debut).avec(debut + PAR_FICHIER).faire();
    {
        Requete page(m_base, "INSERT INTO pages(id, titre, texte) VALUES(?, ?, ?)"), mots(m_base, "INSERT INTO mots(rowid, texte) VALUES(?, ?)");
        for (int i = 0; i < textes.size() && bien; ++i)
            if (const qint64 n = debut + pages[i].numero; !index[i].isEmpty() && n < debut + PAR_FICHIER)
                bien = page.avec(n).avec(pages[i].titre).avec(textes[i]).faire() && mots.avec(n).avec(index[i]).faire();
    }
    executer(bien ? "COMMIT" : "ROLLBACK");
    if (!sqlite3_get_autocommit(m_base)) { // disque plein, par exemple
        executer("ROLLBACK");
        return false;
    }
    return bien;
}

void BaseTextes::retirer(const QVector<qint64> &fichiers)
{
    if (fichiers.isEmpty())
        return;
    QMutexLocker l(&ecriture());
    executer("BEGIN IMMEDIATE");
    for (const qint64 id : fichiers) {
        const qint64 debut = id * PAR_FICHIER;
        for (const char *sql : {"DELETE FROM mots WHERE rowid >= ? AND rowid < ?", "DELETE FROM pages WHERE id >= ? AND id < ?"})
            Requete(m_base, sql).avec(debut).avec(debut + PAR_FICHIER).faire();
        Requete(m_base, "DELETE FROM fichiers WHERE id = ?").avec(id).faire();
    }
    executer("COMMIT; PRAGMA incremental_vacuum");
}

void BaseTextes::chercher(const QStringList &termes, const std::function<bool(qint64, int)> &visiter)
{
    if (termes.isEmpty())
        return;
    QStringList q;
    for (const QString &t : termes) // un ou deux caractères : le mot entier, car trop de mots commencent ainsi
        q << u'"' + t + u'"' + (t.size() > 2 ? QStringLiteral("*") : QString());
    Requete r(m_base, "SELECT rowid FROM mots WHERE mots MATCH ? ORDER BY rowid");
    for (r.avec(q.join(QStringLiteral(" AND "))); r.ligne();)
        if (const qint64 n = r.nombre(0); !visiter(n / PAR_FICHIER, int(n % PAR_FICHIER)))
            return;
}

BaseTextes::Page BaseTextes::page(qint64 fichier, int numero)
{
    Requete r(m_base, "SELECT titre, texte FROM pages WHERE id = ?");
    if (!r.avec(fichier * PAR_FICHIER + numero).ligne())
        return {};
    return {numero, r.texte(0), QString::fromUtf8(qUncompress(r.octets(1)))};
}

QString BaseTextes::simplifier(const QString &texte, QVector<int> *places)
{
    QString r;
    r.reserve(texte.size());
    if (places)
        places->clear();
    for (int i = 0; i < texte.size(); ++i) {
        const QChar c = texte[i];
        if (c.unicode() < 128) {
            r += c.toLower();
            if (places)
                places->append(i);
            continue;
        }
        const int n = c.isHighSurrogate() && i + 1 < texte.size() ? 2 : 1;
        QString s;
        for (const QChar d : texte.mid(i, n).normalized(QString::NormalizationForm_KD))
            if (!d.isMark())
                s += d;
        s = s.toCaseFolded();
        if (places)
            places->insert(places->size(), s.size(), i);
        r += s;
        i += n - 1;
    }
    return r;
}

QStringList BaseTextes::termes(const QString &recherche)
{
    static const QRegularExpression MORCEAU(QStringLiteral("\"([^\"]*)\"?|[^\\s\"]+")), RESTE(QStringLiteral("[^\\p{L}\\p{N}]+"));
    QStringList r;
    for (auto i = MORCEAU.globalMatch(simplifier(QString(recherche).replace(u'«', u'"').replace(u'»', u'"').replace(u'“', u'"').replace(u'”', u'"'))); i.hasNext();) {
        const auto m = i.next();
        const QString t = (m.capturedLength(1) >= 0 && m.captured().startsWith(u'"') ? m.captured(1) : m.captured()).replace(RESTE, QStringLiteral(" ")).trimmed();
        if (!t.isEmpty() && !r.contains(t))
            r << t;
    }
    return r;
}

QVector<std::pair<int, int>> BaseTextes::trouver(const QString &simple, const QString &terme)
{
    QString motif = QStringLiteral("(?<![\\p{L}\\p{N}])") + terme.split(u' ').join(QStringLiteral("[^\\p{L}\\p{N}]+"));
    if (terme.size() <= 2)
        motif += QStringLiteral("(?![\\p{L}\\p{N}])");
    QVector<std::pair<int, int>> r;
    for (auto i = QRegularExpression(motif, QRegularExpression::UseUnicodePropertiesOption).globalMatch(simple); i.hasNext();) {
        const auto m = i.next();
        r.append({int(m.capturedStart()), int(m.capturedLength())});
    }
    return r;
}
