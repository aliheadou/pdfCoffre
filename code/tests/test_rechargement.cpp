#include "interface/OngletPdf.h"
#include "interface/Fiches.h"
#include "interface/Theme.h"
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QScrollBar>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTreeWidget>
#include <QtTest>
#include <filesystem>
#include <csignal>

// Un PDF ouvert suit son fichier, avec de vraies compilations LaTeX.
class TestRechargement : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
public:
    ~TestRechargement() override { delete &Fiches::instance(); } // avant d'effacer m_dir, où il écrit

private:

    QString fichier(const QString &nom) const { return m_dir.path() + "/projet été/" + nom; }

    // n sections d'une page. Chaque page porte un carré noir en haut ou, avec
    // « bas », en bas : de quoi reconnaître la version affichée.
    void ecrire(int n, bool bas = false, const QString &fin = {}) const
    {
        const QString carre = "\\noindent\\rule{8cm}{8cm}\\par";
        QFile f(fichier("article.tex"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QString("\\documentclass{article}\\usepackage[T1]{fontenc}\\usepackage{hyperref}\\begin{document}\n"
                        "\\count255=1 \\loop\\ifnum\\count255<%1 \\section{Partie \\the\\count255}\n"
                        "%2 Le mot chlorophylle. %3\\newpage\\advance\\count255 by 1 \\repeat\n%4\\end{document}\n")
                    .arg(n + 1)
                    .arg(bas ? "" : carre, bas ? "\\vfill" + carre : "", fin)
                    .toUtf8());
    }

    // Compile en laissant l'application tourner ; « pendant » est appelé sans cesse.
    int compiler(const QStringList &options = {"-interaction=batchmode"}, const std::function<void()> &pendant = [] {}, int tuerApres = -1,
                 const QString &moteur = "pdflatex") const
    {
        QProcess p;
        p.setWorkingDirectory(fichier({}));
        p.setStandardOutputFile(QProcess::nullDevice());
        p.setStandardInputFile(QProcess::nullDevice());
        p.start(moteur, options + QStringList{"article"});
        if (!p.waitForStarted())
            return -1;
        QElapsedTimer t;
        t.start();
        while (p.state() != QProcess::NotRunning && t.elapsed() < 30000) {
            QTest::qWait(10);
            pendant();
            // Interrompue seulement une fois le PDF commencé.
            if (tuerApres >= 0 && QFileInfo(fichier("article.pdf")).size() > tuerApres && !finPresente())
                p.kill();
        }
        return p.exitStatus() == QProcess::CrashExit ? -2 : p.exitCode();
    }

    bool finPresente() const
    {
        QFile f(fichier("article.pdf"));
        return f.open(QIODevice::ReadOnly) && f.readAll().right(1024).contains("%%EOF");
    }

    // Où est le carré noir de la page courante ? 'h', 'b', ou '-' si on ne le voit pas.
    static char carre(OngletPdf *o)
    {
        const QImage i = o->vue()->viewport()->grab().toImage();
        const QRect r = o->vue()->rectPage(o->vue()->pageCourante());
        const auto noir = [&](double fraction) {
            const QPoint p(r.x() + r.width() * 3 / 10, r.y() + int(r.height() * fraction));
            return i.rect().contains(p) && i.pixelColor(p).lightness() < 60;
        };
        return noir(0.3) ? 'h' : noir(0.7) ? 'b' : '-';
    }

    std::unique_ptr<OngletPdf> ouvrir(const QString &chemin, bool attendre = true) const
    {
        auto o = std::make_unique<OngletPdf>(chemin, std::nullopt);
        o->resize(900, 1000);
        o->show();
        o->charger();
        if (attendre && !QTest::qWaitFor([&] { return o->estCharge(); }))
            qFatal("chargement trop long");
        o->vue()->definirMode(PdfVue::PageEntiere);
        return o;
    }

    static QString fil(OngletPdf *o)
    {
        return o->findChild<QLabel *>("fil")->text();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", (m_dir.path() + "/config").toUtf8());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nulle/part");
        Theme::instance().demarrer(); // avec le style de l'application
        qRegisterMetaType<PdfTravail::Etat>();
        QVERIFY(QDir().mkpath(fichier({})));
        if (QStandardPaths::findExecutable("pdflatex").isEmpty())
            QSKIP("pdflatex absent");
    }

    void recompilation()
    {
        ecrire(40);
        QCOMPARE(compiler(), 0);
        QCOMPARE(compiler(), 0); // le sommaire demande deux passages
        auto o = ouvrir(fichier("article.pdf"));
        auto *v = o->vue();
        QCOMPARE(v->infos().nbPages(), 40);
        v->allerA({5, 0});
        o->retenir();
        v->definirZoom(0.8);
        v->allerA({20, 0.05});
        QTRY_VERIFY(v->pageRendue(20));
        QCOMPARE(carre(o.get()), 'h');
        const auto p = v->position();
        QLineEdit autre; // le clavier est ailleurs : il doit y rester
        autre.show();
        autre.activateWindow();
        autre.setFocus();
        QTRY_VERIFY(autre.hasFocus());

        QSignalSpy pages(v, &PdfVue::pageChangee);
        for (const bool bas : {true, false, true}) {
            ecrire(40, bas);
            int vides = 0;
            QCOMPARE(compiler({"-interaction=batchmode"}, [&] { vides += carre(o.get()) == '-'; }), 0);
            QTRY_COMPARE(carre(o.get()), bas ? 'b' : 'h');
            QCOMPARE(vides, 0); // jamais de page blanche entre les deux versions
            QCOMPARE(v->position().page, p.page);
            QCOMPARE(v->position().decalage, p.decalage);
            QCOMPARE(v->zoom(), 0.8);
            QCOMPARE(v->mode(), PdfVue::Libre);
        }
        QVERIFY(autre.hasFocus());
        for (const auto &x : pages)
            QCOMPARE(x[0].toInt(), 20);
        o->precedent(); // l'historique a survécu
        QCOMPARE(v->pageCourante(), 5);
        QVERIFY(!fil(o.get()).contains("version"));
    }

    void compilationInterrompue()
    {
        ecrire(400);
        QCOMPARE(compiler(), 0);
        auto o = ouvrir(fichier("article.pdf"));
        QTRY_VERIFY(o->vue()->pageRendue(0));
        QSignalSpy recharge(o->findChild<PdfTravail *>(), &PdfTravail::recharge);
        ecrire(400, true);
        QCOMPARE(compiler({"-interaction=batchmode"}, [] {}, 1000), -2);
        QVERIFY(!finPresente());
        // Une page jamais affichée vient toujours de l'ancienne version.
        o->vue()->allerA({333, 0});
        QTRY_VERIFY(o->vue()->pageRendue(333));
        QCOMPARE(carre(o.get()), 'h');
        QVERIFY(!fil(o.get()).contains("incomplet")); // pas tout de suite
        QTRY_VERIFY(fil(o.get()).contains("fichier incomplet"));
        QCOMPARE(recharge.size(), 0);
        // Selon l'endroit de l'arrêt, le .aux coupé donne une erreur à LaTeX, mais le PDF est entier.
        QVERIFY(compiler() >= 0);
        QVERIFY(finPresente());
        QTRY_COMPARE(carre(o.get()), 'b');
        QCOMPARE(o->vue()->pageCourante(), 333);
        QTRY_VERIFY(!fil(o.get()).contains("incomplet"));
        QCOMPARE(recharge.size(), 1);
    }

    void compilationEnErreur()
    {
        ecrire(30);
        QCOMPARE(compiler(), 0);
        auto o = ouvrir(fichier("article.pdf"));
        QTRY_VERIFY(o->vue()->pageRendue(0));
        ecrire(30, true, "\\commandeinconnue");
        QCOMPARE(compiler({"-interaction=batchmode", "-halt-on-error"}), 1);
        QVERIFY(!QFile::exists(fichier("article.pdf"))); // LaTeX l'a effacé
        o->vue()->allerA({22, 0});
        QTRY_VERIFY(o->vue()->pageRendue(22));
        QCOMPARE(carre(o.get()), 'h');
        QTRY_VERIFY(fil(o.get()).contains("fichier absent"));
        ecrire(30, true);
        QCOMPARE(compiler(), 0);
        QTRY_COMPARE(carre(o.get()), 'b');
        QCOMPARE(o->vue()->pageCourante(), 22);
        QTRY_VERIFY(!fil(o.get()).contains("absent"));
    }

    void lualatex()
    {
        if (QStandardPaths::findExecutable("luatex").isEmpty())
            QSKIP("luatex absent");
        // luatex seul : lualatex écrirait un cache de polices dans le dossier personnel.
        const auto texte = [&](const char *mot) {
            QFile f(fichier("article.tex"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray("\\outputmode=1 ") + mot + " \\vfill\\eject deux \\bye\n");
        };
        texte("un");
        QCOMPARE(compiler({"-interaction=batchmode"}, [] {}, -1, "luatex"), 0);
        auto o = ouvrir(fichier("article.pdf"));
        QCOMPARE(o->vue()->infos().nbPages(), 2);
        texte("un \\vfill\\eject un et demi");
        QCOMPARE(compiler({"-interaction=batchmode"}, [] {}, -1, "luatex"), 0);
        QTRY_COMPARE(o->vue()->infos().nbPages(), 3);
    }

    void moinsDePagesPuisRetour()
    {
        ecrire(30);
        QCOMPARE(compiler(), 0);
        auto o = ouvrir(fichier("article.pdf"));
        auto *v = o->vue();
        v->definirMode(PdfVue::Largeur);
        for (const bool continu : {true, false}) {
            v->definirContinu(continu);
            v->allerA({24, 0.1});
            ecrire(4);
            QCOMPARE(compiler(), 0);
            QTRY_COMPARE(v->infos().nbPages(), 4);
            QCOMPARE(v->pageCourante(), 3);
            QTRY_VERIFY(v->pageRendue(3));
            ecrire(30);
            QCOMPARE(compiler(), 0);
            QTRY_COMPARE(v->infos().nbPages(), 30);
            QCOMPARE(v->pageCourante(), 24);
            QCOMPARE(v->position().decalage, 0.1);
        }
        // Sauf si l'utilisateur s'est déplacé entre-temps.
        ecrire(4);
        QCOMPARE(compiler(), 0);
        QTRY_COMPARE(v->infos().nbPages(), 4);
        v->allerA({1, 0});
        ecrire(30);
        QCOMPARE(compiler(), 0);
        QTRY_COMPARE(v->infos().nbPages(), 30);
        QCOMPARE(v->pageCourante(), 1);
    }

    void rechercheGardee()
    {
        ecrire(20);
        QCOMPARE(compiler(), 0);
        auto o = ouvrir(fichier("article.pdf"));
        auto *v = o->vue();
        v->chercher("chlorophylle");
        QTRY_COMPARE(v->nbResultats(), 20);
        for (int i = 0; i < 6; ++i)
            v->resultatSuivant(true);
        QCOMPARE(v->resultatCourant(), 7);
        const auto p = v->position();
        ecrire(25, true);
        QCOMPARE(compiler(), 0);
        QTRY_COMPARE(v->nbResultats(), 25);
        QCOMPARE(v->resultatCourant(), 7);
        QCOMPARE(v->position().page, p.page);
        QCOMPARE(v->position().decalage, p.decalage);
        ecrire(3);
        QCOMPARE(compiler(), 0);
        QTRY_COMPARE(v->nbResultats(), 3);
        QTRY_VERIFY(v->resultatCourant() >= 1); // le septième n'existe plus
    }

    void sommaireGarde()
    {
        const auto texte = [&](int n) {
            QFile f(fichier("article.tex"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("\\documentclass{article}\\usepackage[bookmarksopen=false]{hyperref}\\begin{document}\n");
            for (int i = 1; i <= n; ++i)
                f.write(QString("\\section{Partie %1}\\subsection{Suite %1}Texte\\newpage\n").arg(i).toUtf8());
            f.write("\\end{document}\n");
        };
        texte(12);
        QCOMPARE(compiler(), 0);
        QCOMPARE(compiler(), 0);
        auto o = ouvrir(fichier("article.pdf"));
        auto *arbre = o->findChild<QTreeWidget *>();
        QCOMPARE(arbre->topLevelItemCount(), 12);
        QVERIFY(arbre->isVisible());
        const bool avant = arbre->topLevelItem(4)->isExpanded();
        arbre->topLevelItem(4)->setExpanded(!avant);
        texte(14);
        QCOMPARE(compiler(), 0);
        QCOMPARE(compiler(), 0);
        QTRY_COMPARE(arbre->topLevelItemCount(), 14);
        QCOMPARE(arbre->topLevelItem(4)->isExpanded(), !avant);
        QCOMPARE(arbre->topLevelItem(5)->isExpanded(), avant);

        o->basculerSommaire(); // masqué : il ne revient pas tout seul
        QVERIFY(!arbre->isVisible());
        QFile::remove(fichier("article.out"));
        QFile::remove(fichier("article.aux"));
        QCOMPARE(compiler(), 0); // premier passage : PDF sans sommaire
        QTRY_COMPARE(arbre->topLevelItemCount(), 0);
        QCOMPARE(compiler(), 0);
        QTRY_COMPARE(arbre->topLevelItemCount(), 14);
        QVERIFY(!arbre->isVisible());
    }

    void remplacementEtEffacement()
    {
        const auto poser = [&](const char *source) {
            QVERIFY(QFile::copy(QString(DONNEES "/") + source, fichier("neuf")));
            std::filesystem::rename(fichier("neuf").toStdString(), fichier("livre.pdf").toStdString());
        };
        poser("principal.pdf");
        auto o = ouvrir(fichier("livre.pdf"));
        const int n = o->vue()->infos().nbPages();
        for (int i = 0; i < 3; ++i) { // la surveillance doit survivre à chaque remplacement
            poser("annexe été à 2.pdf");
            QTRY_VERIFY(o->vue()->infos().nbPages() != n);
            poser("principal.pdf");
            QTRY_COMPARE(o->vue()->infos().nbPages(), n);
        }
        for (int i = 0; i < 2; ++i) {
            QVERIFY(QFile::remove(fichier("livre.pdf")));
            QTest::qWait(300);
            QCOMPARE(o->vue()->infos().nbPages(), n);
            QVERIFY(QFile::copy(DONNEES "/annexe été à 2.pdf", fichier("livre.pdf")));
            QTRY_VERIFY(o->vue()->infos().nbPages() != n);
            poser("principal.pdf");
            QTRY_COMPARE(o->vue()->infos().nbPages(), n);
        }
        // Fichier quelconque à la place : l'ancienne version reste.
        QFile f(fichier("livre.pdf"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("ceci n'est pas un PDF\n%%EOF\n");
        f.close();
        QTRY_VERIFY(fil(o.get()).contains("illisible"));
        QCOMPARE(o->vue()->infos().nbPages(), n);
    }

    void ancienLivreReecritSurPlace()
    {
        // Ni récent ni compilé ici : lu au fur et à mesure, et non gardé en mémoire.
        QVERIFY(QFile::copy(DONNEES "/principal.pdf", fichier("vieux.pdf")));
        QFile f(fichier("vieux.pdf"));
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.setFileTime(QDateTime::currentDateTime().addYears(-1), QFileDevice::FileModificationTime));
        f.close();
        auto o = ouvrir(fichier("vieux.pdf"));
        const int n = o->vue()->infos().nbPages();
        QTRY_VERIFY(o->vue()->pageRendue(0) && o->vue()->pageRendue(1)); // le haut de la seconde est visible
        const QImage avant = o->vue()->viewport()->grab().toImage();
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("%PDF-1.5\n");
        f.flush();
        QTest::qWait(300);
        o->vue()->allerA({n - 1, 0}); // illisible pour l'instant, sans dommage
        QTest::qWait(100);
        o->vue()->allerA({0, 0});
        QCOMPARE(o->vue()->viewport()->grab().toImage(), avant);
        QFile bon(DONNEES "/annexe été à 2.pdf");
        QVERIFY(bon.open(QIODevice::ReadOnly));
        f.seek(0);
        f.write(bon.readAll());
        f.close();
        QTRY_VERIFY(o->vue()->infos().nbPages() != n);
        QTRY_VERIFY(o->vue()->pageRendue(0));
    }

    void ouvertPendantLaCompilation()
    {
        ecrire(400);
        QCOMPARE(compiler({"-interaction=batchmode"}, [] {}, 1000), -2);
        auto o = ouvrir(fichier("article.pdf"), false);
        QTest::qWait(300);
        QVERIFY(!o->estCharge());
        QVERIFY(compiler() >= 0 && finPresente()); // le .aux coupé peut donner une erreur à LaTeX
        QTRY_VERIFY(o->estCharge());
        QCOMPARE(o->vue()->infos().nbPages(), 400);
    }

    void rechargerALaDemande()
    {
        // Sans marque de fin : lisible, mais jamais rechargé tout seul.
        QFile source(DONNEES "/principal.pdf");
        QVERIFY(source.open(QIODevice::ReadOnly));
        QByteArray contenu = source.readAll();
        contenu.replace("%%EOF", "%%FIN");
        const auto poser = [&] {
            QFile f(fichier("sansfin.pdf"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(contenu);
        };
        poser();
        auto o = ouvrir(fichier("sansfin.pdf"));
        QSignalSpy recharge(o->findChild<PdfTravail *>(), &PdfTravail::recharge);
        QTest::qWait(300);
        poser();
        QTest::qWait(500);
        QCOMPARE(recharge.size(), 0);
        o->recharger();
        QTRY_COMPARE(recharge.size(), 1);
        o->recharger(); // même inchangé
        QTRY_COMPARE(recharge.size(), 2);
        QFile::remove(fichier("sansfin.pdf"));
        o->recharger();
        QTRY_VERIFY(fil(o.get()).contains("fichier absent")); // réponse immédiate
        QVERIFY(o->vue()->infos().nbPages() > 0);
    }

    void motDePasseRetenu()
    {
        QVERIFY(QFile::copy(DONNEES "/protege.pdf", fichier("secret.pdf")));
        auto o = ouvrir(fichier("secret.pdf"), false);
        QInputDialog *d = nullptr;
        QTRY_VERIFY((d = o->findChild<QInputDialog *>()));
        // Tant que le mot de passe est attendu, un changement ne redemande rien.
        QFile f(fichier("secret.pdf"));
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.setFileTime(QDateTime::currentDateTime().addSecs(-60), QFileDevice::FileModificationTime));
        QTest::qWait(400);
        QCOMPARE(o->findChildren<QInputDialog *>().size(), 1);
        d->setTextValue("secret");
        d->accept();
        QTRY_VERIFY(o->estCharge());
        QSignalSpy recharge(o->findChild<PdfTravail *>(), &PdfTravail::recharge);
        QVERIFY(f.setFileTime(QDateTime::currentDateTime().addSecs(-30), QFileDevice::FileModificationTime));
        QTRY_COMPARE(recharge.size(), 1);
        QCOMPARE(o->findChildren<QInputDialog *>(Qt::FindDirectChildrenOnly).size(), 0);
    }

    void deuxOngletsMemeFichier()
    {
        QVERIFY(QFile::copy(DONNEES "/principal.pdf", fichier("double.pdf")));
        auto a = ouvrir(fichier("double.pdf"));
        auto b = ouvrir(fichier("double.pdf"));
        const int n = a->vue()->infos().nbPages();
        const auto remplacer = [&](const char *source) {
            QFile::remove(fichier("double.pdf"));
            QVERIFY(QFile::copy(QString(DONNEES "/") + source, fichier("double.pdf")));
        };
        remplacer("annexe été à 2.pdf");
        QTRY_VERIFY(a->vue()->infos().nbPages() != n && b->vue()->infos().nbPages() != n);
        a.reset(); // le second reste surveillé
        remplacer("principal.pdf");
        QTRY_COMPARE(b->vue()->infos().nbPages(), n);
        // Fichier déplacé : la surveillance suit.
        QVERIFY(QFile::rename(fichier("double.pdf"), fichier("ailleurs.pdf")));
        b->recharger();
        QTRY_VERIFY(fil(b.get()).contains("fichier absent"));
        QSignalSpy recharge(b->findChild<PdfTravail *>(), &PdfTravail::recharge);
        b->definirChemin(fichier("ailleurs.pdf"));
        QTRY_VERIFY(!fil(b.get()).contains("absent"));
        QCOMPARE(recharge.size(), 0); // même fichier : rien à relire
        QVERIFY(QFile::remove(fichier("ailleurs.pdf")));
        QVERIFY(QFile::copy(DONNEES "/annexe été à 2.pdf", fichier("ailleurs.pdf")));
        QTRY_VERIFY(b->vue()->infos().nbPages() != n);
    }
};

QTEST_MAIN(TestRechargement)
#include "test_rechargement.moc"
