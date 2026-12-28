#include "coffre/Coffre.h"
#include "coffre/Explorateur.h"
#include "interface/Arborescence.h"
#include "interface/BarreRecherche.h"
#include "interface/Fenetre.h"
#include "interface/Fiches.h"
#include "interface/Seance.h"
#include "interface/Theme.h"
#include "markdown/LiensMd.h"
#include "pdf/Liens.h"
#include "reglages/Fichier.h"
#include "reglages/Lecture.h"
#include "reglages/Session.h"
#include <QAbstractTextDocumentLayout>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QSaveFile>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextTable>
#include <QToolButton>
#include <QTreeWidget>
#include <QtTest>
#include <array>

using namespace Markdown;

class FenetreTest : public Fenetre
{
public:
    QStringList messages, dehors, adresses, djvu, homonymes, aOuvrir;
    QString dossierPropose;
    int choix = 0;

protected:
    void prevenir(const QString &t) override { messages << t; }
    void ouvrirAdresse(const QString &a) override { adresses << a; }
    void ouvrirDehors(const QString &c, bool demander) override { dehors << (demander ? "? " : "") + QFileInfo(c).fileName(); }
    void ouvrirDjvu(const QString &c, int page) override { djvu << QFileInfo(c).fileName() + " " + QString::number(page); }
    bool confirmer(const QString &, const QString &) override { return true; }
    QStringList demanderFichiers(const QString &dossier) override
    {
        dossierPropose = dossier;
        return aOuvrir;
    }
    QString choisirHomonyme(const QStringList &l) override
    {
        homonymes = l;
        return l.value(choix);
    }
};

// Un faux catalogue, avec tous les cas à reconnaître : liens partant
// de la racine du coffre alors que le fichier est dans « _catalogue », barres
// échappées dans les tableaux, ancres ^id, appels repliés, DjVu avec page.
class TestMarkdown : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
public:
    ~TestMarkdown() override { delete &Fiches::instance(); } // avant d'effacer m_dir, où il écrit

private:
    QString m_racine;
    static constexpr int FICHES = 12;

    QString d(const QString &nom) const { return m_racine + "/" + nom; }
    QString catalogue() const { return d("_catalogue/CATALOGUE.md"); }
    static QString nom(int i) { return QString("Télédétection, tome %1 (Auteur, A.; Autre, B.)").arg(i); }
    void creer(const QString &f, const QByteArray &texte = "x") const
    {
        QVERIFY(QDir().mkpath(QFileInfo(f).path()));
        QFile x(f);
        QVERIFY(x.open(QIODevice::WriteOnly));
        x.write(texte);
    }
    static QString texte(int fiches = FICHES)
    {
        QStringList l{"---", "genere: oui", "---", "# Catalogue", "", "12 documents · niveaux : 🟢 Débutant → 🟠 Avancé ^top", "",
                      "**Sommaire** : [[#Par domaine]] · [[#Parcours de lecture par niveau|Parcours]] · [[Méthode]] · [[notes/Méthode#Suite|suite]] · "
                      "[site](https://exemple.org/a%20b)", "",
                      "## Par domaine", "", "### Optique", "",
                      "| Titre | Auteurs | Année | Niveau | Capteurs | Applications | Fiche |", "|---|---|---|---|---|---|---|"};
        for (int i = 1; i <= fiches; ++i)
            l << QString("| [[%1.pdf\\|Tome %2]] | Auteur, Autre et al. | 20%2 | 🟠 Avancé | Optique, Thermique, Micro-ondes | Agriculture, Hydrologie | "
                         "[[#^tome-%2\\|↓ fiche %2]] |").arg(nom(i)).arg(i, 2, 10, QChar('0'));
        l << "" << "### Radar" << "" << "[[Imagerie/Radar.pdf#page=2|Radar, page 2]] ; [[atlas.djvu#page=335|atlas]] ; [[atlas.djvu|atlas entier]] ; "
                                         "[[manuel.epub|manuel]] ; [[script.py|script]] ; [[absent.pdf|absent]]"
          << "" << "[[#^top|↑ haut]]" << "" << "## Parcours de lecture par niveau" << "";
        for (int i = 1; i <= fiches; ++i)
            l << QString("%1. [[%2.pdf|Lire le tome %1]]").arg(i).arg(nom(i));
        l << "" << "## Fiches" << "";
        for (int i = 1; i <= fiches; ++i) {
            l << QString("**Tome %1** — `pdf` ^tome-%1").arg(i, 2, 10, QChar('0')) << "" << QString("📄 Ouvrir : [[%1.pdf|le tome %2]]").arg(nom(i)).arg(i)
              << "" << QString("Résumé du tome %1, avec assez de mots pour occuper plus d'une ligne dans la colonne, comme dans une vraie fiche de lecture.").arg(i)
              << "" << QString("> [!abstract]- Contenu %1").arg(i);
            for (int k = 1; k <= 5; ++k)
                l << QString("> - [[%1.pdf#page=%2|chapitre %3.%2]] — p. %2").arg(nom(i)).arg(k).arg(i);
            l << "" << "[[#^top|↑ haut]]" << "" << "---" << "";
        }
        return l.join('\n');
    }
    Coffre coffre() const
    {
        Coffre c;
        c.nom = "Télédétection";
        c.dossiers = {m_racine};
        Coffres::enregistrer(c);
        return c;
    }
    static QByteArray empreinte(const QString &dossier)
    {
        QStringList l;
        QDirIterator i(dossier, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (i.hasNext()) {
            const QFileInfo f(i.next());
            QString s = f.filePath() + QString::number(f.lastModified().toMSecsSinceEpoch()) + QString::number(f.size());
            if (f.isFile()) {
                QFile x(f.filePath());
                (void)x.open(QIODevice::ReadOnly);
                s += QCryptographicHash::hash(x.readAll(), QCryptographicHash::Sha256).toHex();
            }
            l << s;
        }
        l.sort();
        return QCryptographicHash::hash(l.join('\n').toUtf8(), QCryptographicHash::Sha256);
    }
    static OngletMarkdown *md(const Fenetre &f) { return qobject_cast<OngletMarkdown *>(f.affiche()); }
    OngletMarkdown *ouvrir(FenetreTest &f, const QString &chemin = {})
    {
        f.resize(1300, 850);
        f.show();
        if (f.coffre().id.isEmpty())
            f.definirCoffre(coffre());
        auto *o = f.ouvrirMarkdown(chemin.isEmpty() ? catalogue() : chemin);
        if (!QTest::qWaitFor([&] { return o->estCharge(); }))
            qFatal("markdown non lu");
        QTest::qWait(60); // le temps de disposer la fenêtre
        return o;
    }
    // Endroit de ce texte à l'écran, après l'y avoir amené.
    static QPoint ou(MdVue *v, const QString &texte, int apres = 0)
    {
        const QTextCursor c = v->document()->find(texte, apres, QTextDocument::FindCaseSensitively);
        if (c.isNull())
            return {-1, -1};
        QTextCursor milieu(v->document()); // la première lettre : le reste peut être à la ligne
        milieu.setPosition(c.selectionStart());
        QRect r = v->cursorRect(milieu);
        if (r.top() < 20 || r.bottom() > v->viewport()->height() - 20) {
            v->verticalScrollBar()->setValue(v->verticalScrollBar()->value() + r.top() - v->viewport()->height() / 2);
            r = v->cursorRect(milieu);
        }
        return r.center() + QPoint(2, 0);
    }
    static void cliquer(MdVue *v, const QString &texte, int apres = 0)
    {
        const QPoint p = ou(v, texte, apres);
        QVERIFY2(p.x() >= 0, qPrintable("absent : " + texte));
        QVERIFY2(v->viewport()->rect().contains(p), qPrintable(QString("hors de la vue : %1, %2").arg(p.x()).arg(p.y())));
        QTest::mouseClick(v->viewport(), Qt::LeftButton, {}, p);
    }
    // Première ligne visible, sous la petite marge laissée au-dessus d'un endroit rejoint.
    static QString enHaut(MdVue *v)
    {
        const auto b = v->document()->begin().blockFormat(); // marge du texte, la même partout
        return v->cursorForPosition({int(b.leftMargin()) + 5, 22}).block().text();
    }
    static QTreeWidget *sommaire(OngletMarkdown *o)
    {
        const auto l = o->findChildren<QTreeWidget *>();
        return l.isEmpty() ? nullptr : l.first();
    }
    static Trouvaille chercher(const QString &lien, const QString &origine, const QStringList &coffre, bool wiki = true)
    {
        const std::atomic_bool stop{false};
        return Markdown::trouver({analyser(lien, wiki)}, origine, coffre, stop).first();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", (m_dir.path() + "/config").toUtf8());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nulle/part");
        Theme::instance().demarrer(); // avec le style de l'application
        m_racine = m_dir.path() + "/Remote Sensing";
        creer(catalogue(), texte().toUtf8());
        for (int i = 1; i <= FICHES; ++i)
            QVERIFY(QFile::copy(DONNEES "/principal.pdf", d(nom(i) + ".pdf")));
        QVERIFY(QDir().mkpath(d("Imagerie")));
        QVERIFY(QFile::copy(DONNEES "/principal.pdf", d("Imagerie/Radar.pdf")));
        creer(d("atlas.djvu"));
        creer(d("manuel.epub"));
        creer(d("script.py"));
        creer(d("notes/Méthode.md"), "# Méthode\n\nDébut.\n\n" + QByteArray("Texte.\n\n").repeated(60) + "## Suite\n\nFin. Voir [[CATALOGUE#Fiches]].\n\n"
                                         + QByteArray("Encore.\n\n").repeated(60));
        creer(d("un/Double.pdf"));
        creer(d("deux/Double.pdf"));
    }
    void init() { QDir(Reglages::dossier()).removeRecursively(); }

    // --- Sans interface ---

    void analyseDesLiens()
    {
        QCOMPARE(analyser("https://a.org/b#c", false).genre, Cible::Web);
        QCOMPARE(analyser("mailto:a@b.fr", false).genre, Cible::Web);
        QCOMPARE(analyser("#Un titre", true).genre, Cible::Ici);
        QCOMPARE(analyser("#un%20titre", false).texte, QString("un titre"));
        QCOMPARE(analyser("", true).genre, Cible::Refuse);
        for (const char *l : {"javascript:alert(1)", "obsidian://open?vault=x", "data:text/html,x"})
            QCOMPARE(analyser(l, false).genre, Cible::Refuse);
        const Cible c = analyser("C# avancé.pdf#page=12", true);
        QCOMPARE(c.essais.size(), 3);
        QCOMPARE(c.essais[1].fichier, QString("C# avancé.pdf"));
        QCOMPARE(c.essais[1].ancre, QString("page=12"));
        QCOMPARE(analyser("a%20b.pdf#page=3", false).essais[2].fichier, QString("a b.pdf"));
        QCOMPARE(analyser("a%20b.pdf", true).essais.size(), 1); // [[…]] : à prendre tel quel
        QCOMPARE(pageDe("page=12"), 11);
        QCOMPARE(pageDe("page=3&selection=1,2"), 2);
        QCOMPARE(pageDe("page=0"), -1);
        QCOMPARE(pageDe("^page"), -1);
    }

    void pageDesDjvu()
    {
        QCOMPARE(commandeDjvu("org.gnome.Evince.desktop", "/a b.djvu", 334), (QStringList{"evince", "--page-index=335", "/a b.djvu"}));
        QCOMPARE(commandeDjvu("okularApplication_djvu.desktop", "/a.djvu", 0), (QStringList{"okular", "-p", "1", "/a.djvu"}));
        QVERIFY(commandeDjvu("inconnu.desktop", "/a.djvu", 3).isEmpty());
        QVERIFY(commandeDjvu("", "/a.djvu", 3).isEmpty());
    }

    void rechercheDesFichiers()
    {
        QTemporaryDir t;
        const QString r = t.path() + "/coffre";
        const auto f = [&](const QString &n) { return r + "/" + n; };
        for (const char *n : {"x/y/note.md", "x/voisin.pdf", "voisin.pdf", "C# avancé.pdf", "loin/profond/Unique.pdf", "a/Double.pdf", "b/Double.pdf",
                              "cent%20.pdf", "a b.pdf", "v2.1.md", "loin/.cache/Cache.pdf"})
            creer(f(n));
        creer(t.path() + "/dehors.pdf");
        const QString ici = f("x/y/note.md");
        const auto un = [&](const QString &lien, bool wiki = true) { return chercher(lien, ici, {r}, wiki).fichiers; };
        QCOMPARE(un("voisin.pdf"), QStringList{f("x/voisin.pdf")}); // le plus proche d'abord
        QCOMPARE(un("C# avancé.pdf#page=2"), QStringList{f("C# avancé.pdf")});
        QCOMPARE(chercher("C# avancé.pdf#page=2", ici, {r}).ancre, QString("page=2"));
        QCOMPARE(un("v2.1"), QStringList{f("v2.1.md")}); // un point n'est pas une extension
        QCOMPARE(un("note#Titre#Sous-titre"), QStringList{ici});
        QCOMPARE(chercher("note#Titre#Sous-titre", ici, {r}).ancre, QString("Titre#Sous-titre"));
        QCOMPARE(un("Unique.pdf"), QStringList{f("loin/profond/Unique.pdf")}); // par nom, dans tout le coffre
        QCOMPARE(un("unique.PDF"), QStringList{f("loin/profond/Unique.pdf")});
        QCOMPARE(un("ailleurs/Unique.pdf"), QStringList{f("loin/profond/Unique.pdf")});
        QCOMPARE(un("Double.pdf"), (QStringList{f("a/Double.pdf"), f("b/Double.pdf")}));
        QCOMPARE(un("b/double.pdf"), QStringList{f("b/Double.pdf")});
        QCOMPARE(un("a%20b.pdf", false), QStringList{f("a b.pdf")});
        QCOMPARE(un("cent%20.pdf", false), QStringList{f("cent%20.pdf")});
        QCOMPARE(un("/a b.pdf"), QStringList{f("a b.pdf")}); // depuis la racine du coffre
        QCOMPARE(un(QString("C# avancé.pdf").normalized(QString::NormalizationForm_D)), QStringList{f("C# avancé.pdf")});
        QVERIFY(un("Cache.pdf").isEmpty()); // dossier caché
        QVERIFY(un("dehors.pdf").isEmpty()); // au-dessus du coffre : on n'y va pas
        QVERIFY(un("rien.pdf").isEmpty());
        QVERIFY(un("loin").isEmpty()); // un dossier n'est pas un fichier
    }

    void positionsEnregistrees()
    {
        const PositionMd p{12, -3.5, "Début", 1.25, false, {{"a", true}}};
        Lecture::ecrireMd(catalogue(), p);
        PositionMd l;
        QVERIFY(Lecture::lireMd(catalogue(), l));
        QCOMPARE(l.texte, 12);
        QCOMPARE(l.decalage, -3.5);
        QCOMPARE(l.debut, QString("Début"));
        QCOMPARE(l.zoom, 1.25);
        QCOMPARE(l.sommaire, false);
        QCOMPARE(l.appels, p.appels);
        QVERIFY(Lecture::recents().isEmpty()); // « PDF récents » n'en parle pas
        Lecture::deplacer(m_racine, "/ailleurs");
        QVERIFY(Lecture::lireMd("/ailleurs/_catalogue/CATALOGUE.md", l));
    }

    // --- Dans la fenêtre ---

    void ouvrirDepuisLArborescence()
    {
        const QByteArray avant = empreinte(m_racine);
        FenetreTest f;
        f.resize(1300, 850);
        f.show();
        f.definirCoffre(coffre());
        emit f.arborescence()->fichierChoisi(catalogue());
        auto *o = md(f);
        QVERIFY(o);
        QVERIFY(!f.courant()); // aucun PDF
        QTRY_VERIFY(o->estCharge());
        QCOMPARE(f.windowTitle(), QString("CATALOGUE — Télédétection — pdfCoffre"));
        QVERIFY(o->vue()->hasFocus());
        QVERIFY(f.dehors.isEmpty() && f.messages.isEmpty());
        const QString t = o->vue()->document()->toPlainText();
        for (const char *cache : {"^top", "^tome", "genere", "[[", "\\|", "[!abstract]"})
            QVERIFY2(!t.contains(cache), cache);
        QVERIFY(t.contains("🟢 Débutant"));
        // Une seconde demande montre le même onglet.
        emit f.arborescence()->fichierChoisi(catalogue());
        QCOMPARE(f.nbOnglets(), 1);
        f.close();
        QCOMPARE(empreinte(m_racine), avant);
    }

    void sommaireDesTitres()
    {
        FenetreTest f;
        auto *o = ouvrir(f);
        auto *s = sommaire(o);
        QVERIFY(s && s->isVisible());
        QCOMPARE(s->topLevelItemCount(), 1);
        auto *racine = s->topLevelItem(0);
        QCOMPARE(racine->text(0), QString("Catalogue"));
        QVERIFY(racine->isExpanded());
        QCOMPARE(racine->childCount(), 3);
        QVERIFY(!racine->child(0)->isExpanded());
        QCOMPARE(racine->child(0)->childCount(), 2);
        QTRY_COMPARE(s->currentItem(), racine);
        // Cliquer mène au titre, qui devient le titre courant ; les flèches en reviennent.
        emit s->itemClicked(racine->child(2), 0);
        QCOMPARE(enHaut(o->vue()), QString("Fiches"));
        QTRY_COMPARE(s->currentItem(), racine->child(2));
        o->precedent();
        QCOMPARE(o->vue()->verticalScrollBar()->value(), 0);
        QTRY_COMPARE(s->currentItem(), racine);
        o->suivant();
        QCOMPARE(enHaut(o->vue()), QString("Fiches"));
        // F9 le masque ; le choix est retenu.
        o->basculerSommaire();
        QVERIFY(!s->isVisible());
        o->enregistrerPosition();
        PositionMd p;
        QVERIFY(Lecture::lireMd(catalogue(), p));
        QVERIFY(!p.sommaire);
    }

    void liensVersDesPdf()
    {
        FenetreTest f;
        auto *o = ouvrir(f);
        cliquer(o->vue(), "Tome 03");
        QTRY_VERIFY(f.courant());
        QCOMPARE(f.courant()->chemin(), d(nom(3) + ".pdf")); // au-dessus de _catalogue
        QCOMPARE(f.nbOnglets(), 2);
        QTRY_VERIFY(f.courant()->estCharge());
        QCOMPARE(f.courant()->vue()->pageCourante(), 0);
        f.pdfPrecedent(); // les flèches des onglets reviennent au catalogue
        QCOMPARE(f.affiche(), o);
        cliquer(o->vue(), "Radar, page 2");
        QTRY_VERIFY(f.courant() && f.courant()->chemin() == d("Imagerie/Radar.pdf"));
        QTRY_COMPARE(f.courant()->vue()->pageCourante(), 1);
        QVERIFY(f.messages.isEmpty());
    }

    void liensVersLeReste()
    {
        FenetreTest f;
        auto *o = ouvrir(f);
        auto *v = o->vue();
        cliquer(v, "atlas");
        QTRY_COMPARE(f.djvu, QStringList{"atlas.djvu 334"});
        cliquer(v, "atlas entier");
        QTRY_COMPARE(f.djvu.size(), 2);
        QCOMPARE(f.djvu[1], QString("atlas.djvu -1"));
        cliquer(v, "manuel");
        QTRY_COMPARE(f.dehors, QStringList{"manuel.epub"});
        cliquer(v, "script");
        QTRY_COMPARE(f.dehors.size(), 2);
        QCOMPARE(f.dehors[1], QString("? script.py")); // après confirmation
        cliquer(v, "absent");
        QTRY_COMPARE(f.messages.size(), 1);
        QVERIFY(f.messages[0].contains("absent.pdf"));
        cliquer(v, "site");
        QCOMPARE(f.adresses, QStringList{"https://exemple.org/a%20b"});
        QCOMPARE(f.nbOnglets(), 1);
    }

    void liensEntreMarkdown()
    {
        FenetreTest f;
        auto *o = ouvrir(f);
        cliquer(o->vue(), "Méthode"); // sans dossier ni extension
        QTRY_VERIFY(md(f) != o);
        auto *m = md(f);
        QCOMPARE(m->chemin(), d("notes/Méthode.md"));
        QTRY_VERIFY(m->estCharge());
        QCOMPARE(m->vue()->verticalScrollBar()->value(), 0);
        f.pdfPrecedent();
        cliquer(o->vue(), "suite");
        QTRY_COMPARE(f.affiche(), m); // le même onglet
        QCOMPARE(enHaut(m->vue()), QString("Suite"));
        cliquer(m->vue(), "CATALOGUE");
        QTRY_COMPARE(f.affiche(), o);
        QCOMPARE(enHaut(o->vue()), QString("Fiches"));
        QCOMPARE(f.nbOnglets(), 2);
        // Une ancre demandée avant que le fichier soit lu.
        FenetreTest g;
        g.resize(1300, 850);
        g.show();
        auto *n = g.ouvrirMarkdown(d("notes/Méthode.md"), "Suite");
        QTRY_VERIFY(n->estCharge());
        QCOMPARE(enHaut(n->vue()), QString("Suite"));
        QVERIFY(f.messages.isEmpty() && g.messages.isEmpty());
    }

    void liensInternes()
    {
        FenetreTest f;
        auto *o = ouvrir(f);
        auto *v = o->vue();
        cliquer(v, "Parcours");
        QCOMPARE(enHaut(v), QString("Parcours de lecture par niveau"));
        ou(v, "↓ fiche 05"); // amène le lien à l'écran
        const int tableau = v->verticalScrollBar()->value();
        cliquer(v, "↓ fiche 05");
        QVERIFY(enHaut(v).startsWith("Tome 05"));
        const int apres = v->document()->find("Tome 05 ").position();
        ou(v, "↑ haut", apres);
        const int fiche = v->verticalScrollBar()->value();
        cliquer(v, "↑ haut", apres);
        QVERIFY(v->verticalScrollBar()->value() < 60);
        // Les flèches repassent par chaque endroit quitté, dans l'ordre.
        const auto y = [v] { return v->verticalScrollBar()->value(); };
        o->precedent();
        QVERIFY(qAbs(y() - fiche) <= 1);
        o->precedent();
        QVERIFY(qAbs(y() - tableau) <= 1);
        o->precedent();
        QCOMPARE(y(), 0);
        o->precedent(); // rien avant
        QCOMPARE(y(), 0);
        o->suivant();
        QVERIFY(qAbs(y() - tableau) <= 1);
        o->suivant();
        QVERIFY(qAbs(y() - fiche) <= 1);
        o->allerAncre("^inconnu");
        QCOMPARE(f.messages.size(), 1);
        QVERIFY(f.messages[0].contains("inconnu"));
        QCOMPARE(f.nbOnglets(), 1);
    }

    // Ctrl+O : PDF et markdown, depuis l'accueil comme depuis un onglet.
    void boiteOuvrir()
    {
        FenetreTest f;
        f.resize(1300, 850);
        f.show();
        QVERIFY(QTest::qWaitForWindowActive(&f));
        f.aOuvrir = {catalogue(), d(nom(1) + ".pdf")};
        QTest::keyClick(&f, Qt::Key_O, Qt::ControlModifier);
        QCOMPARE(f.dossierPropose, QDir::homePath());
        QCOMPARE(f.nbOnglets(), 2);
        QVERIFY(f.courant()); // le dernier ouvert, un PDF
        f.aOuvrir = {catalogue()};
        QTest::keyClick(&f, Qt::Key_O, Qt::ControlModifier); // déjà ouvert : son onglet
        QCOMPARE(f.nbOnglets(), 2);
        QVERIFY(md(f));
        QTRY_VERIFY(md(f)->estCharge());
        f.aOuvrir.clear(); // boîte annulée
        QTest::keyClick(&f, Qt::Key_O, Qt::ControlModifier);
        QCOMPARE(f.dossierPropose, QFileInfo(catalogue()).path());
        QCOMPARE(f.nbOnglets(), 2);
        QVERIFY(f.messages.isEmpty() && f.dehors.isEmpty());
    }

    void homonymes()
    {
        const QString m = m_dir.path() + "/Remote Sensing/double.md";
        creer(m, "[[Double.pdf|double]]\n");
        FenetreTest f;
        auto *o = ouvrir(f, m);
        cliquer(o->vue(), "double");
        QTRY_COMPARE(f.homonymes, (QStringList{d("deux/Double.pdf"), d("un/Double.pdf")}));
        QTRY_VERIFY(f.courant());
        QCOMPARE(f.courant()->chemin(), d("deux/Double.pdf"));
        f.pdfPrecedent();
        f.choix = 5; // renoncer
        f.homonymes.clear();
        cliquer(o->vue(), "double");
        QTRY_COMPARE(f.homonymes.size(), 2);
        QCOMPARE(f.affiche(), o);
        QVERIFY(QFile::remove(m));
    }

    void tousLesLiensTrouvent()
    {
        const auto doc = lire(texte());
        QVector<Cible> cibles;
        int internes = 0;
        for (const Feuille &f : doc->feuilles)
            for (const Morceau &m : f.noeud->texte) {
                const Cible c = m.lien.isEmpty() ? Cible{} : analyser(m.lien, m.wiki);
                if (c.genre == Cible::Fichier && !m.lien.contains("absent"))
                    cibles << c;
                if (c.genre == Cible::Ici) {
                    ++internes;
                    QVERIFY2((c.texte.startsWith('^') ? doc->bloc(c.texte.mid(1)) : doc->titre(c.texte)) >= 0, qPrintable(c.texte));
                }
            }
        QCOMPARE(internes, 2 + 1 + 2 * FICHES);
        QCOMPARE(cibles.size(), 2 + 5 + FICHES * (1 + 1 + 1 + 5));
        const std::atomic_bool stop{false};
        for (const Trouvaille &t : Markdown::trouver(cibles, catalogue(), {m_racine}, stop))
            QCOMPARE(t.fichiers.size(), 1);
    }

    // Un grand catalogue.
    void grandCatalogue()
    {
        constexpr int N = 64;
        const QString base = m_dir.path() + "/grand", m = base + "/_catalogue/CATALOGUE.md";
        creer(m, texte(N).toUtf8());
        for (int i = 1; i <= N; ++i)
            creer(base + "/" + nom(i) + ".pdf");
        QVERIFY(texte(N).count('\n') >= 1204);
        QVector<Cible> cibles;
        const auto doc = lire(texte(N));
        for (const Feuille &f : doc->feuilles)
            for (const Morceau &x : f.noeud->texte)
                if (x.lien.contains("tome") && !x.lien.startsWith('#'))
                    cibles << analyser(x.lien, x.wiki);
        QCOMPARE(cibles.size(), N * 8);
        const std::atomic_bool stop{false};
        for (const Trouvaille &x : Markdown::trouver(cibles, m, {base}, stop))
            QCOMPARE(x.fichiers.size(), 1);
        FenetreTest f;
        Coffre c;
        c.nom = "Grand";
        c.dossiers = {base};
        Coffres::enregistrer(c);
        f.definirCoffre(c);
        auto *o = ouvrir(f, m);
        for (int i : {64, 1, 37, 12, 63, 30}) { // d'un bout à l'autre, dans le désordre
            const QString n = QString("%1").arg(i, 2, 10, QChar('0'));
            emit o->vue()->lienActive("#^tome-" + n, true);
            QTRY_VERIFY2(o->vue()->viewport()->rect().contains(o->vue()->cursorRect(o->vue()->document()->find("Tome " + n + " — ")).center()), qPrintable(n));
        }
    }

    void appelsRepliables()
    {
        FenetreTest f;
        auto *o = ouvrir(f);
        auto *v = o->vue();
        const auto montre = [&](const QString &t) { return !v->document()->find(t).isNull(); };
        QVERIFY(!montre("chapitre 2.1"));
        cliquer(v, "Contenu 2");
        QVERIFY(montre("chapitre 2.1"));
        QVERIFY(!montre("chapitre 3.1"));
        // Le clic ne déplace pas ce qu'on regarde.
        const QPoint avant = ou(v, "Contenu 3");
        cliquer(v, "Contenu 3");
        QVERIFY(qAbs(v->cursorRect(v->document()->find("Contenu 3")).center().y() - avant.y()) <= 2);
        cliquer(v, "Contenu 2");
        QVERIFY(!montre("chapitre 2.1"));
        QVERIFY(montre("chapitre 3.1"));
        // Un lien dans un appel déplié.
        cliquer(v, "chapitre 3.4");
        QTRY_VERIFY(f.courant() && f.courant()->chemin() == d(nom(3) + ".pdf"));
        QTRY_COMPARE(f.courant()->vue()->pageCourante(), 3);
        // Retrouvés à la prochaine ouverture.
        o->enregistrerPosition();
        FenetreTest g;
        auto *p = ouvrir(g);
        QVERIFY(!p->vue()->document()->find("chapitre 3.1").isNull());
        QVERIFY(p->vue()->document()->find("chapitre 2.1").isNull());
    }

    void rechercheDansLeTexte()
    {
        FenetreTest f;
        auto *o = ouvrir(f);
        auto *v = o->vue();
        o->ouvrirRecherche();
        auto *champ = o->findChild<BarreRecherche *>()->findChild<QLineEdit *>();
        QVERIFY(champ->hasFocus());
        QTest::keyClicks(champ, "RESUME DU TOME"); // ni accents ni majuscules
        QTRY_COMPARE(v->nbResultats(), FICHES);
        QCOMPARE(v->resultatCourant(), 1);
        QTest::keyClick(champ, Qt::Key_Return);
        QCOMPARE(v->resultatCourant(), 2);
        o->resultat(false);
        o->resultat(false);
        QCOMPARE(v->resultatCourant(), FICHES);
        // Un résultat caché dans un appel le déplie.
        QVERIFY(v->document()->find("chapitre 7.3").isNull());
        champ->setText("chapitre 7.3");
        QTRY_COMPARE(v->nbResultats(), 1);
        const QTextCursor c = v->document()->find("chapitre 7.3");
        QVERIFY(!c.isNull());
        QVERIFY(v->viewport()->rect().contains(v->cursorRect(c)));
        champ->setText("introuvable");
        QTRY_COMPARE(v->nbResultats(), 0);
        QVERIFY(o->fermerRecherche());
        QVERIFY(v->hasFocus());
        QVERIFY(!o->fermerRecherche());
    }

    // Chaque résultat est surligné à sa place, tableaux compris, et Ctrl+G passe de l'un à l'autre.
    void resultatsALeurPlace()
    {
        FenetreTest f;
        auto *o = ouvrir(f);
        auto *v = o->vue();
        for (const int large : {1000, 1876}) {
            f.resize(large, 1000);
            QTest::qWait(30);
            for (const QString &mot : {QString("tome"), QString("avancé"), QString("optique, thermique"), QString("fiche"), QString("2007"), QString("applications")}) {
                v->chercher(mot);
                const auto l = v->extraSelections();
                QVERIFY(!l.isEmpty());
                for (const auto &s : l)
                    QCOMPARE(s.cursor.selectedText().toLower(), mot);
            }
        }
        v->chercher({});
        o->ouvrirRecherche();
        auto *champ = o->findChild<BarreRecherche *>()->findChild<QLineEdit *>();
        champ->setText("avancé");
        QTRY_COMPARE(v->resultatCourant(), 1);
        const int n = v->nbResultats();
        QCOMPARE(n, FICHES + 1);
        // Depuis le champ, puis depuis le texte : un résultat différent à chaque fois, visible, dans l'ordre du texte.
        const auto courant = [v] {
            for (const auto &s : v->extraSelections())
                if (s.format.background().color().green() < 200)
                    return s.cursor;
            return QTextCursor();
        };
        for (QWidget *w : {static_cast<QWidget *>(champ), static_cast<QWidget *>(v)}) {
            w->setFocus();
            for (int i = 1; i < n; ++i) {
                const int avant = courant().position();
                QTest::keyClick(w, Qt::Key_G, Qt::ControlModifier);
                QCOMPARE(v->resultatCourant(), i + 1);
                QCOMPARE(courant().selectedText().toLower(), QString("avancé"));
                QVERIFY(courant().position() > avant);
                QVERIFY(v->viewport()->rect().contains(v->cursorRect(courant()).center()));
            }
            QTest::keyClick(w, Qt::Key_G, Qt::ControlModifier); // après le dernier, le premier
            QCOMPARE(v->resultatCourant(), 1);
        }
        QTest::keyClick(v, Qt::Key_G, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(v->resultatCourant(), n);
    }

    // Tous les liens répondent sous la souris, y compris dans un tableau plus large que le texte.
    void liensSousLaSouris()
    {
        FenetreTest f;
        auto *o = ouvrir(f);
        auto *v = o->vue();
        for (const int large : {1000, 1300, 1700, 2500, -1000, -1300, -1700, -2500}) { // négatif : ligne lisible
            Theme::instance().definirLigneLisible(large < 0);
            f.resize(qAbs(large), 1000);
            QTest::qWait(30);
            int liens = 0;
            for (QTextBlock b = v->document()->begin(); b.isValid(); b = b.next())
                for (auto i = b.begin(); !i.atEnd(); ++i) {
                    const QTextFragment m = i.fragment();
                    if (!m.charFormat().isAnchor())
                        continue;
                    ++liens;
                    QTextCursor c(v->document());
                    c.setPosition(m.position());
                    if (const int y = v->cursorRect(c).top(); y < 20 || y > v->viewport()->height() - 40)
                        v->verticalScrollBar()->setValue(v->verticalScrollBar()->value() + y - 300);
                    const QPoint p = v->cursorRect(c).center() + QPoint(3, 0);
                    QVERIFY2(v->anchorAt(p) == m.charFormat().anchorHref(), qPrintable(QString("%1, fenêtre %2").arg(m.text()).arg(large)));
                }
            QVERIFY(liens > 4 * FICHES);
        }
        // Un vrai clic, puis une sélection à la souris, dans la première colonne.
        const QPoint p = ou(v, "Tome 03");
        QVERIFY(p.x() < v->document()->begin().blockFormat().leftMargin()); // hors de la colonne de texte
        QTest::mouseDClick(v->viewport(), Qt::LeftButton, {}, p);
        QCOMPARE(v->textCursor().selectedText(), QString("Tome"));
        QThread::msleep(QApplication::doubleClickInterval() + 50); // sinon, un ordinateur chargé peut y voir un triple-clic
        QCoreApplication::processEvents();
        QTest::mouseClick(v->viewport(), Qt::LeftButton, {}, p);
        QTRY_VERIFY(f.courant());
        QVERIFY(f.courant()->chemin().endsWith(nom(3) + ".pdf"));
        QVERIFY(f.messages.isEmpty());
        Theme::instance().definirLigneLisible(false);
    }

    // Toute la largeur au départ ; l'option garde le texte dans une colonne, au milieu.
    // Une colonne étroite va à la ligne entre les mots, pas au milieu.
    void motsEntiersDansLesTableaux()
    {
        FenetreTest f;
        const QString chemin = d("etroit.md");
        QFile m(chemin);
        QVERIFY(m.open(QIODevice::WriteOnly));
        m.write("| Document | Niveau | Pages utiles |\n|---|---|---|\n| Bases du rayonnement | débutant | 19, 48, 69 |\n"
                "| Correction atmosphérique et géométrique | intermédiaire | 12, 40 |\n| Géométrie des orbites | avancé | 60 |\n");
        m.close();
        auto *v = ouvrir(f, chemin)->vue();
        int etroites = 0;
        for (int k = 0; k < 3 * 300; ++k) {
            const int large = 460 + k % 300;
            if (large == 460)
                v->definirZoom(std::array{1.0, 0.9, 1.1}[k / 300]);
            v->setFixedWidth(large);
            QCoreApplication::processEvents();
            if (v->document()->size().width() > v->viewport()->width() + 2)
                continue; // trop étroit, même pour les mots
            ++etroites;
            for (QTextBlock b = v->document()->begin(); b.isValid(); b = b.next())
                for (int i = 0; i + 1 < b.layout()->lineCount(); ++i) {
                    const QTextLine l = b.layout()->lineAt(i);
                    const int fin = l.textStart() + l.textLength();
                    QVERIFY2(b.text()[fin - 1].isSpace(), qPrintable(QString("%1 coupé après « %2 », largeur %3").arg(b.text(), b.text().left(fin)).arg(large)));
                }
        }
        QVERIFY(etroites > 800);
        QVERIFY(QFile::remove(chemin));
    }

    void largeurDuTexte()
    {
        const QString m = m_dir.path() + "/largeur.md";
        creer(m, "# Titre\n\n" + QByteArray("mot ").repeated(400) + "\n\n| a | b |\n|---|---|\n| 1 | 2 |\n\n> [!note] Appel\n> texte\n\n## Fin\n\n" + QByteArray("fin\n\n").repeated(80));
        FenetreTest f;
        auto *o = ouvrir(f, m);
        auto *v = o->vue();
        f.resize(1876, 1000);
        QTest::qWait(30);
        const auto bords = [v](const QString &t) {
            const QTextBlock b = v->document()->find(t).block();
            const double x = v->document()->documentLayout()->blockBoundingRect(b).left();
            double gauche = 1e6, droite = 0;
            for (int i = 0; i < b.layout()->lineCount(); ++i) {
                const QRectF l = b.layout()->lineAt(i).naturalTextRect().translated(x, 0);
                gauche = std::min(gauche, l.left());
                droite = std::max(droite, l.right());
            }
            return std::pair{gauche, droite};
        };
        const int large = v->viewport()->width();
        const auto tableau = [&] { return bords("2").first - bords("1").first; };
        QVERIFY(bords("mot").first < 60 && bords("mot").second > large - 100);
        QVERIFY(bords("Titre").first == bords("mot").first);
        QVERIFY(tableau() < 500); // un petit tableau n'est pas étiré
        const double retrait = bords("1").first - bords("mot").first; // la marge de la cellule
        QVERIFY2(retrait > 5 && retrait < 16, qPrintable(QString::number(retrait)));
        o->allerAncre("Fin");
        QCOMPARE(enHaut(v), QString("Fin"));
        Theme::instance().definirLigneLisible(true);
        QCOMPARE(enHaut(v), QString("Fin")); // rien ne bouge
        const auto [g, d] = bords("mot");
        QVERIFY(g > 150 && d < large - 150);
        QVERIFY(qAbs((g + d) / 2 - large / 2.0) < 30);
        FenetreTest autre; // réglage commun
        auto *w = ouvrir(autre, m)->vue();
        autre.resize(1876, 1000);
        QTest::qWait(30);
        QVERIFY(w->document()->begin().blockFormat().leftMargin() > 150);
        Theme::instance().definirLigneLisible(false);
        QCOMPARE(enHaut(v), QString("Fin"));
        QVERIFY(bords("mot").first < 60);
        QVERIFY(w->document()->begin().blockFormat().leftMargin() < 60);
    }

    void copierLeTexte()
    {
        const QString m = m_dir.path() + "/copie.md";
        creer(m, "# Titre\n\nUn **mot** et `code`.\n\n- a\n- [x] b\n\n1. un\n\n| x | y |\n|---|---|\n| 1 | $z^2$ |\n");
        FenetreTest f;
        auto *v = ouvrir(f, m)->vue();
        v->selectAll();
        v->copy();
        QCOMPARE(QApplication::clipboard()->text(), QString("Titre\nUn mot et code.\n- a\n- [x] b\n1. un\nx\ty\n1\t$z^2$"));
        QVERIFY(!QApplication::clipboard()->mimeData()->hasHtml());
    }

    void tableauxEtZoom()
    {
        FenetreTest f;
        auto *o = ouvrir(f);
        auto *v = o->vue();
        const auto verifier = [&] {
            auto *t = QTextCursor(v->document()->find("Auteurs")).currentTable();
            QVERIFY(t);
            const auto cellule = [&](const QTextTableCell &c) { return v->document()->documentLayout()->blockBoundingRect(c.firstCursorPosition().block()); };
            const QRectF r(cellule(t->cellAt(0, 0)).topLeft(), cellule(t->cellAt(0, t->columns() - 1)).bottomRight());
            QVERIFY2(r.left() >= 0 && r.right() <= v->viewport()->width() + 1, qPrintable(QString("%1 à %2").arg(r.left()).arg(r.right())));
            QVERIFY(!v->horizontalScrollBar()->isVisible());
        };
        for (const bool lisible : {true, false}) {
            Theme::instance().definirLigneLisible(lisible);
            for (int large = 1000; large < 1700; large += 23) {
                f.resize(large, 850);
                verifier();
            }
        }
        QCOMPARE(v->zoom(), 1.1);
        o->allerAncre("Fiches");
        for (int i = 0; i < 4; ++i)
            o->zoomer(true);
        QCOMPARE(v->zoom(), 1.5);
        QCOMPARE(enHaut(v), QString("Fiches")); // la position suit
        f.resize(1700, 850);
        verifier();
        f.resize(800, 850); // trop étroit pour sept colonnes : rien n'est perdu
        QVERIFY(v->horizontalScrollBar()->isVisible());
        f.resize(1300, 850);
        o->tailleReelle();
        QCOMPARE(v->zoom(), 1.0);
        QCOMPARE(enHaut(v), QString("Fiches"));
        // Changer d'apparence non plus ne déplace rien.
        Theme::instance().definirInterface(Theme::Sombre);
        QCoreApplication::processEvents();
        QCOMPARE(enHaut(v), QString("Fiches"));
        Theme::instance().definirInterface(Theme::Claire);
        QCoreApplication::processEvents();
        QCOMPARE(enHaut(v), QString("Fiches"));
    }

    void images()
    {
        const QString base = m_dir.path() + "/images";
        QImage i(300, 100, QImage::Format_RGB32);
        i.fill(Qt::red);
        QVERIFY(QDir().mkpath(base + "/schémas et vues"));
        QVERIFY(i.save(base + "/schémas et vues/a b.png"));
        creer(base + "/note.md", "Avant\n\n![vue](sch%C3%A9mas%20et%20vues/a%20b.png)\n\n![[a b.png|120]]\n\n![web](https://exemple.org/x.png)\n\n![[rien.png]]\n");
        FenetreTest f;
        Coffre c;
        c.nom = "Images";
        c.dossiers = {base};
        Coffres::enregistrer(c);
        f.definirCoffre(c);
        auto *o = ouvrir(f, base + "/note.md");
        const auto rouges = [&] {
            const QImage p = o->vue()->viewport()->grab().toImage();
            int n = 0;
            for (int y = 0; y < p.height(); ++y)
                for (int x = 0; x < p.width(); ++x)
                    n += p.pixelColor(x, y) == Qt::red;
            return n;
        };
        QTRY_VERIFY(rouges() > 300 * 100 + 110 * 35); // les deux tailles
        QVERIFY(rouges() < 300 * 100 + 140 * 50);
        cliquer(o->vue(), "web"); // rien n'est téléchargé : un lien
        QCOMPARE(f.adresses, QStringList{"https://exemple.org/x.png"});
    }

    // --- Rechargement ---

    void rechargement()
    {
        const QString m = m_dir.path() + "/suivi.md";
        QString t = texte();
        creer(m, t.toUtf8());
        FenetreTest f;
        auto *o = ouvrir(f, m);
        auto *v = o->vue();
        cliquer(v, "Contenu 4");
        o->allerAncre("^tome-06");
        const QString ici = enHaut(v);
        const double decalage = v->position().decalage;
        QSignalSpy lu(o, &OngletMarkdown::recharge);
        const auto verifier = [&](const QString &present) {
            QTRY_VERIFY(!v->document()->find(present).isNull());
            QCOMPARE(enHaut(v), ici);
            QVERIFY(qAbs(v->position().decalage - decalage) < 2);
            QVERIFY(!v->document()->find("chapitre 4.1").isNull()); // toujours déplié
            QVERIFY(v->document()->find("chapitre 5.1").isNull());
        };
        // Écrit sur place, avec des lignes ajoutées plus haut.
        t.replace("## Par domaine", "Ajout numéro un.\n\nEncore une ligne.\n\n## Par domaine");
        creer(m, t.toUtf8());
        verifier("Ajout numéro un");
        // Remplacé par un autre fichier, comme le font gedit et d'autres éditeurs.
        t.replace("numéro un", "numéro deux");
        QSaveFile s(m);
        QVERIFY(s.open(QIODevice::WriteOnly) && s.write(t.toUtf8()) > 0 && s.commit());
        verifier("Ajout numéro deux");
        // Renommé en sauvegarde puis réécrit, comme vim.
        t.replace("numéro deux", "numéro trois");
        QVERIFY(QFile::rename(m, m + "~"));
        creer(m, t.toUtf8());
        verifier("Ajout numéro trois");
        // Vidé puis écrit peu après : jamais affiché vide.
        const qsizetype avant = lu.size();
        creer(m, "");
        QTest::qWait(450);
        QCOMPARE(lu.size(), avant);
        t.replace("numéro trois", "numéro quatre");
        creer(m, t.toUtf8());
        verifier("Ajout numéro quatre");
        // L'historique aussi suit : retour là où l'on était.
        o->precedent();
        QVERIFY(enHaut(v) != ici);
        o->suivant();
        QCOMPARE(enHaut(v), ici);
        QVERIFY(f.messages.isEmpty());
    }

    void fichierAbsentPuisRevenu()
    {
        const QString m = m_dir.path() + "/instable.md";
        creer(m, "# Un\n\ntexte\n");
        FenetreTest f;
        auto *o = ouvrir(f, m);
        const auto *fil = o->findChild<QLabel *>("fil");
        QVERIFY(QFile::remove(m));
        QTRY_VERIFY_WITH_TIMEOUT(fil->text().contains("fichier absent"), 8000); // seulement si cela dure
        QVERIFY(!o->vue()->document()->find("texte").isNull());
        creer(m, "# Deux\n\nrevenu\n");
        QTRY_VERIFY(!o->vue()->document()->find("revenu").isNull());
        QVERIFY(!fil->text().contains("absent"));
        // Vidé pour de bon : on finit par le montrer.
        creer(m, "");
        QTRY_VERIFY(o->vue()->document()->isEmpty());
        // Absent dès l'ouverture : un message, pas de vue.
        auto *a = f.ouvrirMarkdown(m_dir.path() + "/jamais.md");
        QTRY_VERIFY([a] {
            const auto l = a->findChildren<QLabel *>();
            return std::any_of(l.begin(), l.end(), [](const QLabel *x) { return x->text().contains("introuvable"); });
        }());
        QVERIFY(!a->estCharge());
    }

    // Avec de vrais éditeurs, s'ils sont installés.
    void vraisEditeurs()
    {
        const QString m = m_dir.path() + "/editeur.md";
        creer(m, "# Titre\n\nligne mot0\n");
        FenetreTest f;
        auto *o = ouvrir(f, m);
        int n = 0;
        const auto essayer = [&](const QString &programme, const QStringList &arguments) {
            if (QStandardPaths::findExecutable(programme).isEmpty())
                return;
            QProcess p;
            p.start(programme, arguments);
            QVERIFY(p.waitForFinished(10000));
            ++n;
            QTRY_VERIFY2(!o->vue()->document()->find("mot" + QString::number(n)).isNull(), qPrintable(programme));
        };
        const auto regle = [&] { return QString("s/mot%1/mot%2/").arg(n).arg(n + 1); };
        essayer("sed", {"-i", regle(), m});
        essayer("perl", {"-pi", "-e", regle(), m});
        essayer("vim.tiny", {"-u", "NONE", "-es", "-c", "%" + regle(), "-c", "wq", m});
        essayer("vim", {"-u", "NONE", "-es", "-c", "%" + regle(), "-c", "wq", m});
        QVERIFY(n >= 1);
    }

    // --- Coffres et séance ---

    void coffreSansMarkdown()
    {
        const QString base = m_dir.path() + "/que des livres";
        QVERIFY(QDir().mkpath(base));
        QVERIFY(QFile::copy(DONNEES "/lineaire.pdf", base + "/livre.pdf"));
        Coffre c;
        c.nom = "Livres";
        c.dossiers = {base};
        Coffres::enregistrer(c);
        FenetreTest f;
        f.show();
        f.definirCoffre(c);
        QCOMPARE(f.nbOnglets(), 0);
        QTest::qWait(300);
        QVERIFY(f.messages.isEmpty());
        f.ouvrirFichier(base + "/livre.pdf");
        QVERIFY(f.courant());
        QTRY_VERIFY(f.courant()->estCharge());
        QCOMPARE(f.nbOnglets(), 1);
        QVERIFY(f.messages.isEmpty() && f.dehors.isEmpty());
    }

    void reprendreLesOnglets()
    {
        {
            FenetreTest f;
            auto *o = ouvrir(f);
            f.ouvrir(d(nom(1) + ".pdf"));
            f.ouvrirMarkdown(d("notes/Méthode.md"));
            f.ouvrirMarkdown(catalogue());
            o->allerAncre("^tome-08");
            o->zoomer(true);
            f.close();
        }
        const auto e = Session::lire();
        QCOMPARE(e.size(), 1);
        QCOMPARE(e[0].onglets, (QStringList{catalogue(), d(nom(1) + ".pdf"), d("notes/Méthode.md")}));
        QCOMPARE(e[0].actif, 0);
        // Le catalogue a été regénéré entre-temps, avec deux paragraphes de plus au début.
        const QByteArray ancien = texte().toUtf8();
        creer(catalogue(), QByteArray(ancien).replace("## Par domaine", "Neuf.\n\nEncore.\n\n## Par domaine"));
        Seance::instance().demarrer();
        FenetreTest f;
        f.show();
        f.reprendre();
        QCOMPARE(f.nbOnglets(), 3);
        auto *o = md(f);
        QVERIFY(o && o->chemin() == catalogue());
        QTRY_VERIFY(o->estCharge());
        QTRY_VERIFY(enHaut(o->vue()).startsWith("Tome 08"));
        QCOMPARE(o->vue()->zoom(), 1.2);
        QVERIFY(f.messages.isEmpty());
        creer(catalogue(), ancien);
        QApplication::closeAllWindows();
    }

    void outilsReservesAuxPdf()
    {
        FenetreTest f;
        auto *o = ouvrir(f);
        const double zoom = o->vue()->zoom();
        o->vue()->setFocus();
        for (const int touche : {Qt::Key_W, Qt::Key_F, Qt::Key_A, Qt::Key_D, Qt::Key_O, Qt::Key_C, Qt::Key_V, Qt::Key_N, Qt::Key_P})
            QTest::keyClick(o->vue(), Qt::Key(touche));
        QTest::keyClick(o->vue(), Qt::Key_L, Qt::ControlModifier);
        QCOMPARE(o->vue()->zoom(), zoom);
        QCOMPARE(o->vue()->verticalScrollBar()->value(), 0);
        // Ceux qui servent aux deux.
        QTest::keyClick(o->vue(), Qt::Key_Plus);
        QCOMPARE(o->vue()->zoom(), 1.2);
        QTest::keyClick(o->vue(), Qt::Key_End);
        QCOMPARE(o->vue()->verticalScrollBar()->value(), o->vue()->verticalScrollBar()->maximum());
        QTest::keyClick(o->vue(), Qt::Key_Home);
        QCOMPARE(o->vue()->verticalScrollBar()->value(), 0);
        QTest::keyClick(o->vue(), Qt::Key_J);
        QVERIFY(o->vue()->verticalScrollBar()->value() > 0);
        QTest::keyClick(o->vue(), Qt::Key_F, Qt::ControlModifier);
        QVERIFY(o->findChild<BarreRecherche *>()->isVisible());
        QTest::keyClick(o->vue(), Qt::Key_Escape);
        QVERIFY(!o->findChild<BarreRecherche *>()->isVisible());
        QTest::keyClick(o->vue(), Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(f.nbOnglets(), 0);
    }

    void modifierDansLEditeur()
    {
        FenetreTest f;
        auto *o = ouvrir(f);
        for (auto *b : o->findChildren<QToolButton *>())
            if (b->toolTip().startsWith("Modifier"))
                b->click();
        QCOMPARE(f.dehors, QStringList{"CATALOGUE.md"}); // sans demander
    }

    // Une séance complète ne laisse aucune trace dans les dossiers : ni fichier, ni date changée.
    void rienNEstEcritDansLesDossiers()
    {
        const QString note = d("notes/Équations.md");
        creer(note, "# Équations\n\nLa réflectance $\\rho$ :\n\n$$\\rho = \\frac{\\pi L d^2}{E_s \\cos\\theta_s}$$\n\n- [ ] à faire\n\n![[absente.png]]\n");
        const QByteArray avant = empreinte(m_racine);
        {
            FenetreTest f;
            auto *o = ouvrir(f);
            auto *v = o->vue();
            cliquer(v, "Contenu 2");
            cliquer(v, "chapitre 2.3");
            QTRY_VERIFY(f.courant() && f.courant()->estCharge());
            f.ouvrirFichier(catalogue());
            o->ouvrirRecherche();
            o->resultat(true);
            o->fermerRecherche();
            v->definirZoom(1.5);
            Theme::instance().definirLigneLisible(true);
            f.resize(900, 600);
            v->selectAll();
            v->copy();
            o->recharger();
            auto *e = ouvrir(f, note);
            cliquer(e->vue(), "à faire"); // une case ne se coche pas
            e->recharger();
            QTest::qWait(200);
            Theme::instance().definirLigneLisible(false);
            f.close();
        }
        QCOMPARE(empreinte(m_racine), avant);
        QVERIFY(QFile::remove(note));
    }

    // Fermer un onglet pendant une lecture ou la recherche d'un fichier.
    void fermerPendantUneLecture()
    {
        for (int i = 0; i < 20; ++i) {
            FenetreTest f;
            f.show();
            f.definirCoffre(coffre());
            auto *o = f.ouvrirMarkdown(catalogue());
            if (i % 2) {
                QTRY_VERIFY(o->estCharge());
                emit o->vue()->lienActive("absent.pdf", true);
                emit o->vue()->lienActive("Radar.pdf", true);
            }
            emit f.findChild<QTabWidget *>("gauche")->tabCloseRequested(0);
            QCOMPARE(f.nbOnglets(), 0);
            QTest::qWait(i % 3);
        }
        QTest::qWait(100);
    }
};

QTEST_MAIN(TestMarkdown)
#include "test_markdown.moc"
