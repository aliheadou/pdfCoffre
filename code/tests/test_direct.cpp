#include "coffre/Explorateur.h"
#include "coffre/Veilleur.h"
#include "interface/Arborescence.h"
#include "interface/Theme.h"
#include "interface/ListeArbre.h"
#include "interface/Fiches.h"
#include <QDirIterator>
#include <QLineEdit>
#include <QProcess>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QtTest>
#include <memory>

constexpr int LONG = 8000; // ms : large, pour une machine chargée

// Un coffre d'un ou plusieurs dossiers, et son arborescence à l'écran.
struct Banc {
    QTemporaryDir dir;
    std::unique_ptr<Arborescence> a = std::make_unique<Arborescence>();

    QString d(const QString &nom) const { return dir.path() + '/' + nom; }
    void creer(const QString &nom, const QByteArray &texte = "x") const
    {
        QDir().mkpath(QFileInfo(d(nom)).path());
        QFile f(d(nom));
        if (!f.open(QIODevice::WriteOnly) || f.write(texte) != texte.size())
            qFatal("écriture impossible");
    }
    void ouvrir(const QStringList &dossiers, bool tout = false, Coffre::Tri tri = Coffre::NomCroissant)
    {
        Coffre c;
        c.id = "essai";
        c.nom = "Essai";
        for (const QString &x : dossiers)
            c.dossiers << d(x);
        c.toutAfficher = tout;
        c.tri = tri;
        a->definirCoffre(c);
        a->resize(300, 400);
        a->show();
    }
    QTreeWidgetItem *racine(int n = 0) const { return a->arbre()->topLevelItem(n); }
    QTreeWidgetItem *element(const QString &chemin, int n = 0) const // « a/b/c », sans extension
    {
        QTreeWidgetItem *i = racine(n);
        for (const QString &nom : chemin.split('/', Qt::SkipEmptyParts)) {
            QTreeWidgetItem *x = nullptr;
            for (int k = 0; i && k < i->childCount(); ++k)
                if (i->child(k)->text(0) == nom)
                    x = i->child(k);
            i = x;
        }
        return i;
    }
    QStringList noms(const QString &chemin = {}) const
    {
        QStringList r;
        if (const auto *i = element(chemin))
            for (int k = 0; k < i->childCount(); ++k)
                r << i->child(k)->text(0);
        return r;
    }
    QStringList suivis() const
    {
        QStringList r;
        for (const QString &c : Veilleur::instance().suivis())
            r << (c == dir.path() ? "." : c.mid(dir.path().size() + 1));
        return r;
    }
    Explorateur *explorateur() const { return a->findChild<Explorateur *>(); }
};
using L = QStringList;

class TestDirect : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
public:
    ~TestDirect() override { delete &Fiches::instance(); } // avant d'effacer m_dir, où il écrit

private:

    static bool renommer(const QString &de, const QString &vers) { return QDir().rename(de, vers); }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", (m_dir.path() + "/config").toUtf8());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nulle/part");
        Theme::instance().demarrer(); // avec le style de l'application
        qAddPostRoutine([] { // à la sortie, après celle de Veilleur
            const auto tourne = [] {
                for (const QString &t : QDir("/proc/self/task").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                    QFile f("/proc/self/task/" + t + "/comm");
                    if (f.open(QIODevice::ReadOnly) && f.readAll().trimmed() == "QThread")
                        return true;
                }
                return false;
            };
            for (int i = 0; i < 300 && tourne(); ++i) // arrêté, Linux le montre encore un instant
                QThread::msleep(10);
            if (tourne())
                qFatal("la surveillance des dossiers tourne encore pendant la fermeture");
        });
    }

    void fichiers()
    {
        Banc b;
        b.creer("L/b.pdf");
        b.creer("L/sous/x.pdf");
        b.ouvrir({"L"});
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"sous", "b"}), LONG);
        b.element("sous")->setExpanded(true);
        QTRY_COMPARE_WITH_TIMEOUT(b.noms("sous"), L({"x"}), LONG);

        b.creer("L/a.pdf");
        b.creer("L/c.md");
        b.creer("L/image.png"); // n'est pas un document
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"sous", "a", "b", "c"}), LONG);
        QVERIFY(renommer(b.d("L/a.pdf"), b.d("L/z.pdf")));
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"sous", "b", "c", "z"}), LONG);
        QVERIFY(renommer(b.d("L/z.pdf"), b.d("L/sous/z.pdf")));
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"sous", "b", "c"}), LONG);
        QTRY_COMPARE_WITH_TIMEOUT(b.noms("sous"), L({"x", "z"}), LONG);
        QVERIFY(QFile::remove(b.d("L/b.pdf")));
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"sous", "c"}), LONG);
    }

    void dossiers()
    {
        Banc b;
        b.creer("L/seul.pdf");
        b.creer("L/A/B/x.pdf");
        b.ouvrir({"L"});
        QTRY_VERIFY_WITH_TIMEOUT(b.element("A"), LONG);
        b.element("A")->setExpanded(true);
        QTRY_VERIFY_WITH_TIMEOUT(b.element("A/B"), LONG);
        b.element("A/B")->setExpanded(true);
        QTRY_VERIFY_WITH_TIMEOUT(b.element("A/B/x"), LONG);
        QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("L/A/B"), LONG);

        // Renommé : il reste déplié, et son contenu est toujours suivi.
        QVERIFY(renommer(b.d("L/A"), b.d("L/Z")));
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"Z", "seul"}), LONG);
        QTRY_COMPARE_WITH_TIMEOUT(b.noms("Z/B"), L({"x"}), LONG);
        QVERIFY(b.element("Z")->isExpanded() && b.element("Z/B")->isExpanded());
        b.creer("L/Z/B/y.pdf");
        QTRY_COMPARE_WITH_TIMEOUT(b.noms("Z/B"), L({"x", "y"}), LONG);

        QVERIFY(QDir(b.d("L/Z")).removeRecursively());
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"seul"}), LONG);
        QVERIFY(QFile::remove(b.d("L/seul.pdf")));
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"aucun document"}), LONG);
        b.creer("L/retour.pdf");
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"retour"}), LONG);
    }

    // Déplié à l'instant où il manque, un sous-dossier se remplit quand il revient.
    void depliePendantUneAbsence()
    {
        Banc b;
        b.creer("L/A/un.pdf");
        b.ouvrir({"L"});
        QTRY_VERIFY_WITH_TIMEOUT(b.element("A"), LONG);
        QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("L"), LONG);
        QSignalSpy lectures(b.explorateur(), &Explorateur::contenu);
        QVERIFY(renommer(b.d("L/A"), b.d("ailleurs")));
        b.element("A")->setExpanded(true);
        QTRY_COMPARE_WITH_TIMEOUT(lectures.size(), 1, LONG);
        QVERIFY(renommer(b.d("ailleurs"), b.d("L/A")));
        QTRY_COMPARE_WITH_TIMEOUT(b.noms("A"), L({"un"}), LONG);
        b.creer("L/A/deux.pdf"); // et il est de nouveau suivi
        QTRY_COMPARE_WITH_TIMEOUT(b.noms("A"), L({"deux", "un"}), LONG);
    }

    // Un autre dossier prend la place de celui qui est déplié.
    void dossierRemplace()
    {
        Banc b;
        b.creer("L/A/un.pdf");
        b.creer("neuf/deux.pdf");
        b.ouvrir({"L"});
        QTRY_VERIFY_WITH_TIMEOUT(b.element("A"), LONG);
        b.element("A")->setExpanded(true);
        QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("L/A"), LONG);
        QVERIFY(renommer(b.d("L/A"), b.d("vieux")));
        QVERIFY(renommer(b.d("neuf"), b.d("L/A")));
        QTRY_COMPARE_WITH_TIMEOUT(b.noms("A"), L({"deux"}), LONG);
        b.creer("L/A/trois.pdf");
        QTRY_COMPARE_WITH_TIMEOUT(b.noms("A"), L({"deux", "trois"}), LONG);
        QVERIFY(QDir(b.d("L/A")).removeRecursively()); // supprimé puis recréé aussitôt
        b.creer("L/A/quatre.pdf");
        QTRY_COMPARE_WITH_TIMEOUT(b.noms("A"), L({"quatre"}), LONG);
        b.creer("L/A/cinq.pdf");
        QTRY_COMPARE_WITH_TIMEOUT(b.noms("A"), L({"cinq", "quatre"}), LONG);
        QVERIFY(b.element("A")->isExpanded());
    }

    void rienNeBouge()
    {
        Banc b;
        for (int k = 100; k < 300; ++k)
            b.creer(QString("L/f%1.pdf").arg(k));
        b.creer("L/dossier/x.pdf");
        b.ouvrir({"L"}, false, Coffre::NomDecroissant);
        QTRY_COMPARE_WITH_TIMEOUT(b.racine()->childCount(), 201, LONG);
        b.element("dossier")->setExpanded(true);
        QTRY_VERIFY_WITH_TIMEOUT(b.element("dossier/x"), LONG);
        b.a->designer(b.d("L/f180.pdf"));
        auto *arbre = b.a->arbre();
        auto *choisi = arbre->currentItem();
        QCOMPARE(choisi, b.element("f180"));
        arbre->verticalScrollBar()->setValue(100);
        auto *haut = arbre->itemAt(0, 0);
        QVERIFY(haut && haut != b.racine());
        const int y = arbre->visualItemRect(haut).top();
        QSignalSpy vide(arbre->model(), &QAbstractItemModel::modelReset), otes(arbre->model(), &QAbstractItemModel::rowsRemoved),
            tries(arbre->model(), &QAbstractItemModel::layoutChanged);

        b.creer("L/f999.pdf"); // au-dessus de la partie visible
        b.creer("L/f150b.pdf");
        b.creer("L/autre/y.pdf");
        QTRY_COMPARE_WITH_TIMEOUT(b.racine()->childCount(), 204, LONG);
        QCOMPARE(arbre->itemAt(0, 0), haut);
        QCOMPARE(arbre->visualItemRect(haut).top(), y);
        QCOMPARE(otes.size(), 0);
        QVERIFY(QFile::remove(b.d("L/f290.pdf")));
        QTRY_COMPARE_WITH_TIMEOUT(b.racine()->childCount(), 203, LONG);
        QCOMPARE(arbre->itemAt(0, 0), haut);
        QCOMPARE(arbre->visualItemRect(haut).top(), y);

        QCOMPARE(arbre->currentItem(), choisi);
        QVERIFY(b.element("dossier")->isExpanded() && b.element("dossier/x"));
        QCOMPARE(vide.size() + tries.size(), 0);
        QCOMPARE(otes.size(), 1);
        const L noms = b.noms(); // dans l'ordre demandé
        QCOMPARE(noms.mid(0, 4), L({"dossier", "autre", "f999", "f299"}));
        QCOMPARE(noms.indexOf("f150b"), noms.indexOf("f150") - 1);

        // Le PDF affiché, supprimé puis revenu bien plus tard, est de nouveau en évidence.
        QVERIFY(QFile::remove(b.d("L/f180.pdf")));
        QTRY_VERIFY_WITH_TIMEOUT(!b.element("f180"), LONG);
        QVERIFY(!arbre->currentItem());
        const int position = arbre->verticalScrollBar()->value();
        b.creer("L/f180.pdf");
        QTRY_VERIFY_WITH_TIMEOUT(b.element("f180"), LONG);
        QCOMPARE(arbre->currentItem(), b.element("f180"));
        QVERIFY(qAbs(arbre->verticalScrollBar()->value() - position) <= 1);
    }

    void triParDate()
    {
        Banc b;
        b.creer("L/vieux.pdf");
        QTest::qWait(20);
        b.creer("L/recent.pdf");
        b.ouvrir({"L"}, false, Coffre::Recents);
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"recent", "vieux"}), LONG);
        QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("L"), LONG);
        QTest::qWait(20);
        b.creer("tampon.pdf", "nouvelle version");
        QVERIFY(QFile::remove(b.d("L/vieux.pdf")));
        QVERIFY(renommer(b.d("tampon.pdf"), b.d("L/vieux.pdf"))); // comme un enregistrement
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"vieux", "recent"}), LONG);
    }

    void dossierSansDocument()
    {
        Banc b;
        b.creer("L/seul.pdf");
        b.ouvrir({"L"});
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"seul"}), LONG);
        QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("L"), LONG);
        // Aussitôt, puis bien après, puis en profondeur.
        QVERIFY(QDir().mkdir(b.d("L/X")));
        b.creer("L/X/x.pdf");
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"X", "seul"}), LONG);
        QVERIFY(QDir().mkpath(b.d("L/Y/a/b")));
        QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("L/Y/a/b"), LONG);
        QCOMPARE(b.noms(), L({"X", "seul"}));
        b.creer("L/Y/a/b/y.pdf");
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"X", "Y", "seul"}), LONG);
        // Le dernier document s'en va.
        QVERIFY(QFile::remove(b.d("L/Y/a/b/y.pdf")));
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"X", "seul"}), LONG);
        b.creer("L/X/deux.pdf");
        QVERIFY(QFile::remove(b.d("L/X/x.pdf"))); // il en reste un
        QTest::qWait(2500);
        QCOMPARE(b.noms(), L({"X", "seul"}));
        QVERIFY(QDir(b.d("L/X")).removeRecursively());
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"seul"}), LONG);
    }

    void compilation()
    {
        for (int essai = 1;; ++essai) {
            Banc b;
            for (const char *n : {"these.pdf", "these.tex", "these.aux", "these.log", "annexe.pdf"})
                b.creer(QString("L/") + n);
            b.ouvrir({"L"}, true); // « Tout afficher » : le cas le plus agité
            QTRY_COMPARE_WITH_TIMEOUT(b.racine()->childCount(), 5, LONG);
            QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("L"), LONG);
            b.a->designer(b.d("L/these.pdf"));
            auto *pdf = b.a->arbre()->currentItem();
            QVERIFY(pdf);
            QSignalSpy otes(b.a->arbre()->model(), &QAbstractItemModel::rowsRemoved), lectures(b.explorateur(), &Explorateur::contenu);
            QElapsedTimer t;
            t.start();
            QElapsedTimer sansPdf;
            qint64 absence = 0;
            // Trois compilations de 2 s : le PDF manque 0,4 s, les autres fichiers changent sans cesse.
            for (int tour = 0; tour < 3; ++tour)
                for (int k = 0; k < 40; ++k) {
                    if (k == 0) {
                        QVERIFY(QFile::remove(b.d("L/these.pdf")));
                        sansPdf.start();
                    }
                    if (k == 8) {
                        b.creer("L/these.pdf", QByteArray(5000 + tour, 'x'));
                        absence = qMax(absence, sansPdf.elapsed());
                    }
                    QVERIFY(QFile::remove(b.d("L/these.aux")));
                    b.creer("L/these.aux", QByteArray(100 * k, 'x'));
                    b.creer("L/these.log", QByteArray(1000 * k, 'x'));
                    QTest::qWait(50);
                }
            const qint64 duree = t.elapsed();
            QTest::qWait(2500);
            // Ordinateur trop chargé : le PDF a vraiment manqué plus longtemps que le délai de
            // l'arborescence (0,7 s), qui a raison de le retirer. On recommence.
            if (absence > 700 && essai < 3)
                continue;
            QVERIFY2(otes.isEmpty(), qPrintable(QString("clignotement ; PDF absent %1 ms").arg(absence)));
            QCOMPARE(b.a->arbre()->currentItem(), pdf);
            qInfo("compilations pendant %lld ms : %lld lectures", duree, qlonglong(lectures.size()));
            QVERIFY(lectures.size() <= 2 * duree / 1000 + 4);
            lectures.clear();
            QTest::qWait(2500);
            QCOMPARE(lectures.size(), 0); // au repos, plus rien
            return;
        }
    }

    void vraiLatex()
    {
        const QString latex = QStandardPaths::findExecutable("pdflatex");
        if (latex.isEmpty())
            QSKIP("pdflatex n'est pas installé");
        Banc b;
        const QByteArray bon = "\\documentclass{article}\\begin{document}\\tableofcontents\\section{Un}Texte\\end{document}\n";
        b.creer("L/essai.tex", bon);
        b.creer("L/autre.pdf");
        b.ouvrir({"L"});
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"autre"}), LONG);
        QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("L"), LONG);
        const auto compiler = [&] {
            QProcess p;
            p.setWorkingDirectory(b.d("L"));
            p.start(latex, {"-interaction=nonstopmode", "essai.tex"});
            QTRY_VERIFY_WITH_TIMEOUT(p.state() == QProcess::NotRunning, 40000);
        };
        compiler();
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"autre", "essai"}), LONG);
        QSignalSpy otes(b.a->arbre()->model(), &QAbstractItemModel::rowsRemoved);
        compiler();
        b.creer("L/essai.tex", "\\documentclass{article}\\begin{document}Texte \\inconnue\\end{document}\n"); // erreur
        compiler();
        b.creer("L/essai.tex", bon);
        compiler();
        QTest::qWait(2000);
        QCOMPARE(b.noms(), L({"autre", "essai"}));
        QCOMPARE(otes.size(), 0);
    }

    void surveillanceLimitee()
    {
        Banc b;
        b.creer("L/A/B/C/x.pdf");
        b.creer("L/A/B/y.pdf");
        b.creer("L/D/E/z.pdf");
        b.creer("L/sources/code/x.py");
        b.creer("M/m.pdf");
        b.ouvrir({"L", "M"});
        QTRY_COMPARE_WITH_TIMEOUT(b.suivis(), L({"."}), LONG); // repliés : seulement leur présence
        b.racine()->setExpanded(true);
        const L ouvert{".", "L", "L/A", "L/A/B", "L/D", "L/D/E", "L/sources", "L/sources/code"};
        QTRY_COMPARE_WITH_TIMEOUT(b.suivis(), ouvert, LONG);
        b.element("A")->setExpanded(true);
        QTRY_VERIFY_WITH_TIMEOUT(b.element("A/B"), LONG);
        b.element("A/B")->setExpanded(true);
        QTRY_COMPARE_WITH_TIMEOUT(b.suivis(), L({".", "L", "L/A", "L/A/B", "L/A/B/C", "L/D", "L/D/E", "L/sources", "L/sources/code"}), LONG);

        // Une seconde fenêtre sur le même dossier, puis fermée.
        {
            Arborescence autre;
            Coffre c;
            c.id = "autre";
            c.dossiers = {b.d("M")};
            autre.definirCoffre(c);
            QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("M"), LONG);
            b.element("A")->setExpanded(false);
            QTRY_VERIFY_WITH_TIMEOUT(!b.suivis().contains("L/A/B/C"), LONG);
            QVERIFY(b.suivis().contains("M"));
        }
        QTRY_COMPARE_WITH_TIMEOUT(b.suivis(), ouvert, LONG);

        // Un dossier replié n'est plus lu ; ce qui y a changé se voit en le dépliant.
        b.racine()->setExpanded(false);
        QTRY_COMPARE_WITH_TIMEOUT(b.suivis(), L({"."}), LONG);
        QSignalSpy lectures(b.explorateur(), &Explorateur::contenu);
        b.creer("L/A/B/nouveau.pdf");
        b.creer("L/nouveau.pdf");
        QTest::qWait(1500);
        QCOMPARE(lectures.size(), 0);
        b.racine()->setExpanded(true);
        QTRY_VERIFY_WITH_TIMEOUT(b.element("nouveau"), LONG);
        b.element("A")->setExpanded(true); // A/B était resté déplié
        QTRY_VERIFY_WITH_TIMEOUT(b.element("A/B/nouveau"), LONG);

        b.a->definirCoffre({});
        QTRY_COMPARE_WITH_TIMEOUT(b.suivis(), L(), LONG);
    }

    // Comme si Ubuntu refusait les surveillances : le reste continue de marcher.
    void plafond()
    {
        Banc b;
        for (int k = 0; k < 30; ++k)
            b.creer(QString("L/d%1/x.pdf").arg(k));
        Veilleur::instance().definirPlafond(10);
        b.ouvrir({"L"});
        QTRY_COMPARE_WITH_TIMEOUT(b.racine()->childCount(), 30, LONG);
        QTRY_COMPARE_WITH_TIMEOUT(b.suivis().size(), 10, LONG);
        QVERIFY(b.suivis().contains("L")); // le plus utile d'abord
        Veilleur::instance().definirPlafond(0);
        QCOMPARE(b.suivis(), L());
        QTest::qWait(1500); // annonces déjà en route
        b.creer("L/neuf.pdf");
        QTest::qWait(1500);
        QVERIFY(!b.element("neuf"));
        QSignalSpy annonce(b.a.get(), &Arborescence::changements);
        b.a->actualiser();
        QTRY_COMPARE_WITH_TIMEOUT(annonce.size(), 1, LONG);
        b.a->appliquerActualisation();
        QTRY_VERIFY_WITH_TIMEOUT(b.element("neuf"), LONG);
        Veilleur::instance().definirPlafond(4000);
        b.creer("L/direct.pdf");
        QTRY_VERIFY_WITH_TIMEOUT(b.element("direct"), LONG);
    }

    void dossierAbsent()
    {
        Banc b;
        b.creer("disque/L/A/x.pdf");
        b.creer("disque/M/m.pdf");
        b.ouvrir({"disque/L", "disque/M"});
        b.racine()->setExpanded(true); // M reste replié
        QTRY_VERIFY_WITH_TIMEOUT(b.element("A"), LONG);
        b.element("A")->setExpanded(true);
        QTRY_VERIFY_WITH_TIMEOUT(b.element("A/x"), LONG);
        QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("disque"), LONG);
        const auto grise = [&](int n) { return b.racine(n)->text(1) == "absent" && b.racine(n)->data(0, ListeArbre::RoleOpacite).isValid(); };
        QSignalSpy demandes(b.a.get(), &Arborescence::relocaliser);

        QVERIFY(renommer(b.d("disque/L"), b.d("disque/ailleurs")));
        QTRY_VERIFY_WITH_TIMEOUT(grise(0), LONG);
        QCOMPARE(b.racine()->childCount(), 0);
        QVERIFY(!grise(1));
        QVERIFY(renommer(b.d("disque/ailleurs"), b.d("disque/L")));
        QTRY_VERIFY_WITH_TIMEOUT(!grise(0) && b.element("A/x"), LONG); // redéplié comme avant
        b.creer("disque/L/A/y.pdf");
        QTRY_VERIFY_WITH_TIMEOUT(b.element("A/y"), LONG);

        // Tout le disque : c'est plus haut qu'il faut guetter son retour.
        QVERIFY(QDir(b.d("disque")).removeRecursively());
        QTRY_VERIFY_WITH_TIMEOUT(grise(0) && grise(1), LONG);
        QTRY_COMPARE_WITH_TIMEOUT(b.suivis(), L({"."}), LONG);
        b.creer("disque/L/A/x.pdf");
        b.creer("disque/M/m.pdf");
        QTRY_VERIFY_WITH_TIMEOUT(!grise(0) && !grise(1) && b.element("A/x"), LONG);
        QCOMPARE(demandes.size(), 0); // aucune question posée
    }

    // Remplacé en un instant : ni grisé, ni vidé.
    void dossierAbsentUnInstant()
    {
        Banc b;
        b.creer("L/A/x.pdf");
        b.ouvrir({"L"});
        QTRY_VERIFY_WITH_TIMEOUT(b.element("A"), LONG);
        b.element("A")->setExpanded(true);
        QTRY_VERIFY_WITH_TIMEOUT(b.element("A/x") && b.suivis().contains("L/A"), LONG);
        QSignalSpy otes(b.a->arbre()->model(), &QAbstractItemModel::rowsRemoved);
        QVERIFY(renommer(b.d("L"), b.d("K")));
        QTest::qWait(450);
        QVERIFY(renommer(b.d("K"), b.d("L")));
        QTest::qWait(2500);
        QCOMPARE(b.racine()->text(1), QString());
        QCOMPARE(otes.size(), 0);
        b.creer("L/y.pdf");
        b.creer("L/A/z.pdf");
        QTRY_VERIFY_WITH_TIMEOUT(b.element("y") && b.element("A/z"), LONG);
    }

    void actualiserInchange()
    {
        Banc b;
        b.creer("L/a.pdf", "aaa");
        b.creer("L/b.pdf", "bb");
        b.ouvrir({"L"});
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"a", "b"}), LONG);
        QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("L"), LONG);
        QTest::qWait(300); // premier état du coffre
        b.creer("L/c.pdf");
        QVERIFY(QFile::remove(b.d("L/a.pdf")));
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"b", "c"}), LONG);
        QList<Changements> annonces;
        connect(b.a.get(), &Arborescence::changements, this, [&](const Changements &c) { annonces << c; });
        b.a->actualiser();
        QTRY_COMPARE_WITH_TIMEOUT(annonces.size(), 1, LONG);
        QCOMPARE(annonces[0].ajoutes, L({b.d("L/c.pdf")}));
        QCOMPARE(annonces[0].disparus, L({b.d("L/a.pdf")}));
        b.a->appliquerActualisation();
        b.a->actualiser();
        QTRY_COMPARE_WITH_TIMEOUT(annonces.size(), 2, LONG);
        QVERIFY(annonces[1].aucun());
    }

    void filtreIntact()
    {
        Banc b;
        b.creer("L/A/chat.pdf");
        b.creer("L/chien.pdf");
        b.ouvrir({"L"});
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"A", "chien"}), LONG);
        QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("L"), LONG);
        auto *filtre = b.a->findChild<QLineEdit *>();
        filtre->setText("ch");
        QTRY_COMPARE_WITH_TIMEOUT(b.a->trouves()->topLevelItemCount(), 2, LONG);
        b.a->trouves()->setCurrentItem(b.a->trouves()->topLevelItem(1));
        auto *choisi = b.a->trouves()->currentItem();
        QSignalSpy otes(b.a->trouves()->model(), &QAbstractItemModel::rowsRemoved), recherches(b.explorateur(), &Explorateur::resultats);
        b.creer("L/cheval.pdf");
        QTRY_COMPARE_WITH_TIMEOUT(b.noms(), L({"A", "cheval", "chien"}), LONG);
        QVERIFY(b.a->trouves()->isVisible());
        QCOMPARE(filtre->text(), "ch");
        QCOMPARE(b.a->trouves()->currentItem(), choisi);
        QCOMPARE(otes.size() + recherches.size(), 0);
        filtre->clear();
        QTRY_VERIFY_WITH_TIMEOUT(b.a->arbre()->isVisible(), LONG);
        QCOMPARE(b.noms(), L({"A", "cheval", "chien"}));
    }

    void rienNEstEcrit()
    {
        Banc b;
        b.creer("L/A/x.pdf");
        b.creer("L/sources/x.py");
        const auto empreinte = [&] {
            L r;
            QDirIterator i(b.d("L"), QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (i.hasNext()) {
                const QFileInfo f(i.next());
                r << f.filePath() + ' ' + QString::number(f.size()) + ' ' + QString::number(f.lastModified().toMSecsSinceEpoch()) + ' ' + QString::number(f.metadataChangeTime().toMSecsSinceEpoch());
            }
            r.sort();
            return r;
        };
        const L avant = empreinte();
        b.ouvrir({"L"});
        QTRY_VERIFY_WITH_TIMEOUT(b.element("A"), LONG);
        b.element("A")->setExpanded(true);
        QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("L/A") && b.element("A/x"), LONG);
        b.a.reset();
        QCOMPARE(empreinte(), avant);
    }

    void mesure()
    {
        Banc b;
        for (int k = 0; k < 5000; ++k)
            b.creer(QString("L/f%1.pdf").arg(k, 4, 10, QChar('0')));
        b.ouvrir({"L"});
        QTRY_COMPARE_WITH_TIMEOUT(b.racine()->childCount(), 5000, LONG);
        QTRY_VERIFY_WITH_TIMEOUT(b.suivis().contains("L"), LONG);
        b.a->arbre()->verticalScrollBar()->setValue(2500);
        QTest::qWait(500);
        QSignalSpy lectures(b.explorateur(), &Explorateur::contenu);
        // Le plus long moment pendant lequel la fenêtre ne répond pas.
        QElapsedTimer pas;
        qint64 blocage = 0;
        QTimer battement;
        connect(&battement, &QTimer::timeout, this, [&] { blocage = std::max(blocage, pas.nsecsElapsed()); pas.start(); });
        pas.start();
        battement.start(0);
        std::unique_ptr<QThread> autre(QThread::create([&] {
            for (int k = 0; k < 200; ++k) {
                b.creer(QString("L/f%1b.pdf").arg(k * 25, 4, 10, QChar('0')));
                QThread::msleep(10);
            }
        }));
        QElapsedTimer t;
        t.start();
        autre->start();
        QTRY_VERIFY_WITH_TIMEOUT(autre->isFinished(), LONG);
        const qint64 creation = t.elapsed();
        QTRY_COMPARE_WITH_TIMEOUT(b.racine()->childCount(), 5200, LONG);
        const qint64 retard = t.elapsed() - creation;
        QTest::qWait(1500);
        qInfo("200 créations en %lld ms parmi 5 000 fichiers : %lld lectures, dernier fichier montré après %lld ms, blocage le plus long %.1f ms",
              creation, qlonglong(lectures.size()), retard, double(blocage) / 1e6);
        QVERIFY(lectures.size() <= 8);
        QVERIFY(blocage < 500 * qint64(1000000)); // large : la machine peut être chargée
    }
};

QTEST_MAIN(TestDirect)
#include "test_direct.moc"
