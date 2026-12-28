#include "interface/Fenetre.h"
#include "interface/Fiches.h"
#include "interface/Theme.h"
#include "pdf/Liens.h"
#include "pdf/PdfTravail.h"
#include "reglages/Fichier.h"
#include <QClipboard>
#include <QCryptographicHash>
#include <QInputDialog>
#include <QLineEdit>
#include <QScrollBar>
#include <QDialog>
#include <QTreeWidget>
#include <QMimeData>
#include <QSignalSpy>
#include <QTabBar>
#include <QTemporaryDir>
#include <QtTest>

class FenetreTest : public Fenetre
{
public:
    QStringList messages, adresses, dehors;

protected:
    void prevenir(const QString &t) override { messages << t; }
    void ouvrirAdresse(const QString &a) override { adresses << a; }
    void ouvrirDehors(const QString &c, bool) override { dehors << c; }
};

class TestLecteur : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
public:
    ~TestLecteur() override { delete &Fiches::instance(); } // avant d'effacer m_dir, où il écrit

private:
    QString m_livres;

    QString pdf(const QString &nom) const { return m_livres + "/" + nom; }

    // Empreinte complète d'un dossier : noms, tailles, dates et contenu.
    static QByteArray empreinte(const QString &dossier)
    {
        QCryptographicHash h(QCryptographicHash::Sha256);
        for (const QFileInfo &f : QDir(dossier).entryInfoList(QDir::Files | QDir::Hidden | QDir::System, QDir::Name)) {
            QFile x(f.filePath());
            (void)x.open(QIODevice::ReadOnly);
            h.addData((f.fileName() + QString::number(f.lastModified().toMSecsSinceEpoch())).toUtf8());
            h.addData(x.readAll());
        }
        return h.result();
    }

    static OngletPdf *charger(Fenetre &f, const QString &chemin)
    {
        f.resize(1000, 800);
        f.montrerArborescence(false); // comme pour un PDF ouvert directement
        f.show();
        auto *o = f.ouvrir(chemin);
        if (!QTest::qWaitFor([&] { return o->estCharge(); }))
            qFatal("chargement trop long");
        return o;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", (m_dir.path() + "/config").toUtf8());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nulle/part");
        Theme::instance().demarrer(); // avec le style de l'application
        m_livres = m_dir.path() + "/livres à lire";
        QVERIFY(QDir().mkpath(m_livres));
        for (const char *n : {"principal.pdf", "annexe été à 2.pdf", "protege.pdf", "lineaire.pdf"})
            QVERIFY(QFile::copy(QString(DONNEES "/") + n, pdf(n)));
        QVERIFY(QFile::copy(DONNEES "/principal.pdf", pdf("principal copie.pdf")));
    }
    void init() { QFile::remove(Reglages::dossier() + "/lecture.json"); }

    void analyseDesLiens()
    {
        const QString o = pdf("principal.pdf"), a = pdf("annexe été à 2.pdf");
        CibleLien c = analyserLien("annexe été à 2.pdf", o);
        QCOMPARE(c.genre, CibleLien::Pdf);
        QCOMPARE(c.chemin, a);
        c = analyserLien("annexe%20%C3%A9t%C3%A9%20%C3%A0%202.pdf#page=3", o);
        QCOMPARE(c.chemin, a);
        QCOMPARE(c.page, 2);
        c = analyserLien("file:" + a + "#nameddest=section.2", o);
        QCOMPARE(c.chemin, a);
        QCOMPARE(c.nom, QString("section.2"));
        c = analyserLien("file://" + QString::fromLatin1(QUrl::toPercentEncoding(a, "/")), o);
        QCOMPARE(c.chemin, a);
        QCOMPARE(analyserLien("x/../absent.pdf", o).genre, CibleLien::Absent);
        QCOMPARE(analyserLien("x/../absent.pdf", o).chemin, pdf("absent.pdf"));
        QCOMPARE(analyserLien("https://example.org/a#b", o).genre, CibleLien::Web);
        QCOMPARE(analyserLien("", o).genre, CibleLien::Refuse);
        // Un vrai « # » dans un nom de fichier.
        QVERIFY(QFile::copy(o, pdf("C# livre.pdf")));
        QCOMPARE(analyserLien("C# livre.pdf", o).chemin, pdf("C# livre.pdf"));
        QCOMPARE(analyserLien("C# livre.pdf#page=2", o).page, 1);
        QVERIFY(QFile::remove(pdf("C# livre.pdf")));
    }

    void informations()
    {
        FenetreTest f;
        auto *o = charger(f, pdf("principal.pdf"));
        const PdfInfos &i = o->vue()->infos();
        QCOMPARE(i.titre, QString("Document principal"));
        QVERIFY(i.nbPages() >= 5);
        QCOMPARE(i.etiquettes.first(), QString("i"));
        QCOMPARE(i.sommaire.size(), 3);
        QCOMPARE(i.sommaire[1].texte, QString("Premier chapitre"));
        QCOMPARE(i.sommaire[1].enfants.size(), 1);
        const int ch1 = i.sommaire[1].dest.page;
        QVERIFY(ch1 > 0);
        QCOMPARE(i.etiquettes[ch1], QString("1"));
        // Numéro imprimé d'abord, puis position.
        QCOMPARE(OngletPdf::trouverPage("1", i.etiquettes), ch1);
        QCOMPARE(OngletPdf::trouverPage("I", i.etiquettes), 0);
        QCOMPARE(OngletPdf::trouverPage("999", i.etiquettes), -1);
        QCOMPARE(OngletPdf::trouverPage("2", {"a", "b", "c"}), 1);
    }

    void renduEtZoom()
    {
        FenetreTest f;
        auto *v = charger(f, pdf("principal.pdf"))->vue();
        QTRY_VERIFY(v->pageRendue(0));
        QCOMPARE(v->mode(), PdfVue::Largeur);
        v->allerA({2, 0.25});
        const double z = v->zoom();
        v->definirZoom(z * 2);
        QCOMPARE(v->position().page, 2);
        QTRY_VERIFY(v->pageRendue(2));
        v->definirZoom(8); // grande page : seule la zone visible est rendue
        QTRY_VERIFY(v->pageRendue(v->pageCourante()));
        for (int i = 0; i < 20; ++i) {
            v->verticalScrollBar()->setValue(v->verticalScrollBar()->maximum() * i / 20);
            QTest::qWait(20);
        }
        QVERIFY(v->memoireImages() < 300 * 1024 * 1024);
        v->definirMode(PdfVue::PageEntiere);
        QVERIFY(v->rectPage(v->pageCourante()).height() <= v->viewport()->height());
    }

    void liensDuPdf()
    {
        PdfTravail t;
        QSignalSpy charge(&t, &PdfTravail::charge);
        t.charger(pdf("principal.pdf"));
        QVERIFY(charge.wait());
        const auto infos = charge[0][0].value<PdfInfos>();
        QVector<PdfLien> liens;
        connect(&t, &PdfTravail::liensPrets, this, [&](int, const QVector<PdfLien> &l) { liens = l; });
        t.demanderLiens(infos.sommaire[1].dest.page);
        QTRY_COMPARE(liens.size(), 6);
        for (const auto &l : liens) {
            QVERIFY(l.zone.width() > 0 && l.zone.height() > 0);
            QVERIFY(QRectF(0, 0, 1, 1).contains(l.zone));
        }

        FenetreTest f;
        auto *o = charger(f, pdf("principal.pdf"));
        const int ch1 = infos.sommaire[1].dest.page, ch2 = infos.sommaire[2].dest.page;
        o->allerA({ch1, 0});

        f.suivreLien(o, liens[0]); // interne
        QCOMPARE(o->vue()->pageCourante(), ch2);
        o->precedent();
        QCOMPARE(o->vue()->pageCourante(), ch1);
        o->suivant();
        QCOMPARE(o->vue()->pageCourante(), ch2);
        o->precedent();

        f.suivreLien(o, liens[1]); // web
        QCOMPARE(f.adresses, QStringList{"https://example.org/page"});

        f.suivreLien(o, liens[2]); // autre PDF, page 3
        QCOMPARE(f.nbOnglets(), 2);
        auto *a = f.courant();
        QCOMPARE(a->chemin(), pdf("annexe été à 2.pdf"));
        QTRY_COMPARE(a->vue()->pageCourante(), 2);
        f.pdfPrecedent(); // retour dans le premier PDF, là où on l'avait laissé
        QCOMPARE(f.courant(), o);
        QCOMPARE(o->vue()->pageCourante(), ch1);
        f.pdfSuivant();
        QCOMPARE(f.courant(), a);
        f.pdfPrecedent();

        f.suivreLien(o, liens[3]); // destination nommée, onglet réutilisé
        QCOMPARE(f.nbOnglets(), 2);
        QTRY_COMPARE(a->vue()->position().page, 1);
        a->precedent(); // le saut fait par le lien est dans l'historique de l'annexe
        QCOMPARE(a->vue()->pageCourante(), 2);
        f.pdfPrecedent();
        QCOMPARE(f.courant(), o);

        f.suivreLien(o, liens[4]); // absent
        QCOMPARE(f.messages.size(), 1);
        QVERIFY(f.messages[0].contains(pdf("absent.pdf")));
        QCOMPARE(f.courant(), o);

        f.suivreLien(o, liens[5]); // \href{run:...}
        QCOMPARE(f.courant(), a);
        QCOMPARE(f.messages.size(), 1);
    }

    void clicSurUnLien()
    {
        FenetreTest f;
        auto *o = charger(f, pdf("principal.pdf"));
        const int ch1 = o->vue()->infos().sommaire[1].dest.page;
        o->allerA({ch1, 0});
        QTRY_VERIFY(o->vue()->pageRendue(ch1));
        QTest::qWait(200);
        // Balaye la page jusqu'à ouvrir l'annexe par un vrai clic.
        const QRect r = o->vue()->rectPage(ch1);
        for (int y = r.top() + 100; y < o->vue()->viewport()->height() && f.nbOnglets() == 1; y += 6) {
            QTest::mouseClick(o->vue()->viewport(), Qt::LeftButton, {}, {r.left() + r.width() * 45 / 100, y});
            if (f.courant() == o && o->vue()->pageCourante() != ch1)
                o->precedent();
        }
        QCOMPARE(f.nbOnglets(), 2);
    }

    void deuxHistoriquesSepares()
    {
        FenetreTest f;
        auto *a = charger(f, pdf("principal.pdf"));
        auto *b = charger(f, pdf("annexe été à 2.pdf"));
        auto *c = charger(f, m_livres + "/principal copie.pdf");
        c->retenir();
        c->allerA({3, 0});

        // Dans le PDF : on ne change jamais d'onglet, même arrivé au début.
        for (int i = 0; i < 3; ++i)
            c->precedent();
        QCOMPARE(f.courant(), c);
        QCOMPARE(c->position().page, 0);
        c->suivant();
        QCOMPARE(c->position().page, 3);

        // Entre PDF : on ne bouge jamais dans les pages.
        f.pdfPrecedent();
        QCOMPARE(f.courant(), b);
        f.pdfPrecedent();
        QCOMPARE(f.courant(), a);
        f.pdfPrecedent();
        QCOMPARE(f.courant(), a);
        f.pdfSuivant();
        f.pdfSuivant();
        QCOMPARE(f.courant(), c);
        QCOMPARE(c->position().page, 3);

        // Fermer le PDF du milieu le retire de l'historique.
        f.pdfPrecedent();
        QCOMPARE(f.courant(), b);
        QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(f.nbOnglets(), 2);
        auto *reste = f.courant();
        f.pdfPrecedent();
        f.pdfPrecedent();
        QVERIFY(f.courant() == a || f.courant() == c);
        f.pdfSuivant();
        f.pdfSuivant();
        QVERIFY(f.courant() == a || f.courant() == c);
        QVERIFY(reste == a || reste == c);
        while (f.nbOnglets())
            QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        f.pdfPrecedent();
        f.pdfSuivant();
        QCOMPARE(f.nbOnglets(), 0);
    }

    // Fermer un onglet montre le suivant, dont la page courante peut changer
    // aussitôt si la fenêtre a changé de taille entre-temps.
    void fermerApresAgrandissement()
    {
        FenetreTest f;
        f.resize(1400, 1000);
        auto *a = charger(f, pdf("principal.pdf"));
        a->vue()->definirMode(PdfVue::PageEntiere);
        a->allerA({1, 0.45});
        charger(f, pdf("annexe été à 2.pdf"));
        for (int i = 0; i < 40; ++i) {
            f.ouvrir(pdf("principal.pdf"));
            a->allerA({1, 0.05 * (i % 20)});
            auto *b = f.ouvrir(pdf("annexe été à 2.pdf"));
            QTRY_VERIFY(b->estCharge());
            f.resize(1400, i % 2 ? 1000 : 420);
            QTest::qWait(1);
            QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
            QCOMPARE(f.courant(), a);
        }
    }

    // Une lecture qui finit derrière un autre onglet ne prend pas le clavier.
    void lectureCachee()
    {
        FenetreTest f;
        auto *a = charger(f, pdf("principal.pdf"));
        QVERIFY(QTest::qWaitForWindowActive(&f));
        for (int i = 0; i < 5; ++i) {
            auto *b = f.ouvrir(pdf("annexe été à 2.pdf"));
            f.ouvrir(pdf("principal.pdf"));
            QVERIFY(!b->estCharge());
            QTRY_VERIFY(b->estCharge());
            QTest::qWait(20);
            QVERIFY(a->vue()->hasFocus());
            f.ouvrir(pdf("annexe été à 2.pdf"));
            QVERIFY(b->vue()->hasFocus());
            QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        }
    }

    void ongletActifDistinct()
    {
        for (const auto choix : {Theme::Sombre, Theme::Claire}) {
            Theme::instance().definirInterface(choix);
            FenetreTest f;
            charger(f, pdf("principal.pdf"));
            charger(f, pdf("annexe été à 2.pdf"));
            auto *barre = f.findChild<QTabWidget *>("gauche")->tabBar();
            const QImage i = barre->grab().toImage();
            // Un trait de couleur en haut, et le fond des outils qui sont dessous.
            const auto &c = Theme::couleurs();
            const QRect inactif = barre->tabRect(0), actif = barre->tabRect(1);
            QCOMPARE(i.pixelColor(actif.center().x(), 7), c.accent);
            QCOMPARE(i.pixelColor(actif.left() + 4, actif.bottom() - 4), c.fond);
            QVERIFY(i.pixelColor(inactif.center().x(), 7) != c.accent);
            QVERIFY(i.pixelColor(inactif.left() + 4, inactif.bottom() - 4) != c.fond);
            QVERIFY(std::abs(inactif.width() - actif.width()) <= 1);
        }
    }

    void raccourcisAffichage()
    {
        FenetreTest f;
        auto *v = charger(f, pdf("principal.pdf"))->vue();
        const auto t = [&](Qt::Key k, Qt::KeyboardModifiers m = {}) { QTest::keyClick(&f, k, m); };
        t(Qt::Key_F);
        QCOMPARE(v->mode(), PdfVue::PageEntiere);
        QVERIFY(v->rectPage(0).height() <= v->viewport()->height());
        t(Qt::Key_W);
        QCOMPARE(v->mode(), PdfVue::Largeur);
        QVERIFY(qAbs(v->rectPage(0).width() - (v->viewport()->width() - 24)) <= 2);
        t(Qt::Key_A);
        QCOMPARE(v->mode(), PdfVue::Automatique);
        for (const auto m : {Qt::KeyboardModifiers(), Qt::KeyboardModifiers(Qt::ControlModifier), Qt::KeyboardModifiers(Qt::KeypadModifier)}) {
            const double z = v->zoom();
            t(Qt::Key_Plus, m);
            QVERIFY(v->zoom() > z * 1.1);
            t(Qt::Key_Minus, m);
            QVERIFY(qAbs(v->zoom() - z) < 1e-6);
        }
        t(Qt::Key_0, Qt::ControlModifier);
        QCOMPARE(v->zoom(), 1.0);
        t(Qt::Key_C);
        QVERIFY(!v->continu());
        t(Qt::Key_C);
        QVERIFY(v->continu());
        t(Qt::Key_F11);
        QVERIFY(f.isFullScreen());
        t(Qt::Key_Escape);
        QVERIFY(!f.isFullScreen());
    }

    void raccourcisDeplacement()
    {
        FenetreTest f;
        auto *o = charger(f, pdf("principal.pdf"));
        auto *v = o->vue();
        auto *b = v->verticalScrollBar();
        const auto t = [&](Qt::Key k, Qt::KeyboardModifiers m = {}) { QTest::keyClick(QApplication::focusWidget() ? QApplication::focusWidget() : &f, k, m); };
        v->setFocus();
        t(Qt::Key_N);
        QCOMPARE(v->pageCourante(), 1);
        t(Qt::Key_PageDown, Qt::ControlModifier);
        QCOMPARE(v->pageCourante(), 2);
        t(Qt::Key_P);
        t(Qt::Key_PageUp, Qt::ControlModifier);
        QCOMPARE(v->pageCourante(), 0);
        t(Qt::Key_PageDown, Qt::ShiftModifier);
        QCOMPARE(v->pageCourante(), 4);
        t(Qt::Key_Home, Qt::ControlModifier);
        QCOMPARE(b->value(), 0);
        t(Qt::Key_End, Qt::ControlModifier);
        QCOMPARE(b->value(), b->maximum());
        t(Qt::Key_Left, Qt::AltModifier);
        QCOMPARE(b->value(), 0);
        t(Qt::Key_J);
        t(Qt::Key_J);
        t(Qt::Key_K);
        QCOMPARE(b->value(), 50);
        t(Qt::Key_End); // dernière page
        QCOMPARE(b->value(), b->maximum());
        QCOMPARE(v->pageCourante(), 4);
        t(Qt::Key_Home); // première page
        QCOMPARE(b->value(), 0);
        QCOMPARE(v->pageCourante(), 0);
        t(Qt::Key_Left, Qt::AltModifier); // le saut est dans l'historique
        QCOMPARE(v->pageCourante(), 4);
        t(Qt::Key_Home);
        t(Qt::Key_Space);
        QVERIFY(b->value() > 300);
        t(Qt::Key_Backspace);
        QCOMPARE(b->value(), 0);
        // Par petites pages, toutes visibles ensemble : n et p avancent quand même.
        v->definirZoom(0.2);
        t(Qt::Key_End, Qt::ControlModifier);
        for (int p = 3; p >= 0; --p) {
            t(Qt::Key_P);
            QCOMPARE(v->pageCourante(), p);
        }
        for (int p = 1; p <= 4; ++p) {
            t(Qt::Key_N);
            QCOMPARE(v->pageCourante(), p);
        }
    }

    void raccourcisDansLesChamps()
    {
        FenetreTest f;
        auto *o = charger(f, pdf("principal.pdf"));
        auto *v = o->vue();
        QTest::keyClick(v, Qt::Key_Slash);
        auto *champ = qobject_cast<QLineEdit *>(QApplication::focusWidget());
        QVERIFY(champ);
        QTest::keyClicks(champ, "wfd+rayonnement n"); // du texte, pas des raccourcis
        QCOMPARE(champ->text(), QString("wfd+rayonnement n"));
        QCOMPARE(v->mode(), PdfVue::Largeur);
        QVERIFY(!v->deuxPages());
        champ->setText("rayonnement");
        QTRY_COMPARE(v->nbResultats(), 4);
        v->setFocus();
        QTest::keyClick(v, Qt::Key_G, Qt::ControlModifier);
        QCOMPARE(v->resultatCourant(), 2);
        QTest::keyClick(v, Qt::Key_F3, Qt::ShiftModifier);
        QCOMPARE(v->resultatCourant(), 1);
        QTest::keyClick(champ, Qt::Key_Escape);
        QVERIFY(!champ->isVisible());
        QCOMPARE(v->nbResultats(), 0);
        // Ctrl+Tab change d'onglet.
        auto *a = charger(f, pdf("annexe été à 2.pdf"));
        QTest::keyClick(a->vue(), Qt::Key_Tab, Qt::ControlModifier);
        QCOMPARE(f.courant(), o);
    }

    void deuxPages()
    {
        FenetreTest f;
        auto *v = charger(f, pdf("principal.pdf"))->vue(); // 5 pages
        QTest::keyClick(&f, Qt::Key_D);
        QVERIFY(v->deuxPages());
        // Comme un livre : 1 seule à droite, puis 2-3 et 4-5 ensemble.
        QVERIFY(v->rectPage(0).left() >= v->viewport()->width() / 2);
        QCOMPARE(v->rectPage(1).top(), v->rectPage(2).top());
        QVERIFY(v->rectPage(1).right() < v->rectPage(2).left());
        QVERIFY(v->rectPage(1).left() >= 0 && v->rectPage(2).right() <= v->viewport()->width());
        QTest::keyClick(&f, Qt::Key_N);
        QCOMPARE(v->pageCourante(), 1);
        QTest::keyClick(&f, Qt::Key_N);
        QCOMPARE(v->pageCourante(), 3);
        QTRY_VERIFY(v->pageRendue(3) && v->pageRendue(4));
        // La page demandée reste la page courante, même à droite, et en revenant à une page.
        v->allerA({2, 0});
        QCOMPARE(v->pageCourante(), 2);
        QTest::keyClick(&f, Qt::Key_D);
        QCOMPARE(v->pageCourante(), 2);
        QTest::keyClick(&f, Qt::Key_D);
        QTest::keyClick(&f, Qt::Key_O);
        QCOMPARE(v->rectPage(0).top(), v->rectPage(1).top());
        QCOMPARE(v->rectPage(2).top(), v->rectPage(3).top());
        QTest::keyClick(&f, Qt::Key_F);
        QVERIFY(v->rectPage(2).height() <= v->viewport()->height());
    }

    void dernierePageGardee()
    {
        FenetreTest f;
        auto *v = charger(f, pdf("principal.pdf"))->vue();
        v->definirZoom(0.4); // plusieurs pages visibles : la dernière n'atteint pas le haut
        v->allerA({4, 0});
        QCOMPARE(v->pageCourante(), 4);
        f.resize(900, 760);
        QTest::qWait(50);
        QCOMPARE(v->pageCourante(), 4);
        v->definirDeuxPages(true);
        QCOMPARE(v->pageCourante(), 4);
        v->definirMode(PdfVue::Largeur);
        QCOMPARE(v->pageCourante(), 4);
    }

    void pageParPage()
    {
        FenetreTest f;
        auto *v = charger(f, pdf("principal.pdf"))->vue();
        QTest::keyClick(&f, Qt::Key_C);
        auto *b = v->verticalScrollBar();
        int gardeFou = 0;
        QVector<int> vues{v->pageCourante()};
        while (vues.last() < 4 && ++gardeFou < 200) {
            v->defiler(0, 200);
            if (v->pageCourante() != vues.last())
                vues << v->pageCourante();
        }
        QCOMPARE(vues, (QVector<int>{0, 1, 2, 3, 4}));
        b->setValue(0);
        v->defiler(0, -200); // remonte au bas de la page précédente
        QCOMPARE(v->pageCourante(), 3);
        QCOMPARE(b->value(), b->maximum());
        // Un résultat de recherche sur une autre page l'affiche.
        v->allerA({0, 0});
        v->chercher("rayonnement");
        QTRY_COMPARE(v->resultatCourant(), 1);
        QCOMPARE(v->pageCourante(), 2);
        QTRY_VERIFY(v->pageRendue(2));
    }

    // Une page qui tient tout juste en hauteur : la barre de défilement la
    // rétrécit, disparaît, la page s'élargit, la barre revient... sans fin.
    void barreALaLimite_data()
    {
        QTest::addColumn<QString>("nom");
        QTest::addColumn<bool>("continu");
        QTest::newRow("page par page") << "principal.pdf" << false;
        QTest::newRow("document court") << "annexe été à 2.pdf" << true;
    }
    void barreALaLimite()
    {
        QFETCH(QString, nom);
        QFETCH(bool, continu);
        FenetreTest f;
        auto *v = charger(f, pdf(nom))->vue();
        PdfTravail travail;
        PdfVue seule(&travail); // sans le reste de la fenêtre, pour choisir librement sa taille
        seule.setFrameShape(QFrame::NoFrame);
        seule.definirDocument(v->infos());
        seule.definirContinu(continu);
        seule.definirMode(PdfVue::Largeur);
        const double r = 841.89 / 595.276 * (continu ? v->infos().nbPages() : 1);
        const int large = 340, haut = int((large - 24) * r) + 18 * (continu ? v->infos().nbPages() + 1 : 2);
        struct Compte : QObject {
            PdfVue *vue;
            int n = 0;
            bool eventFilter(QObject *, QEvent *e) override
            {
                if (e->type() == QEvent::Resize && ++n == 60)
                    vue->definirMode(PdfVue::Libre); // sort de la boucle
                return false;
            }
        } compte;
        compte.vue = &seule;
        seule.viewport()->installEventFilter(&compte);
        seule.resize(large, haut);
        seule.show();
        const int barre = seule.verticalScrollBar()->sizeHint().width();
        QVERIFY(barre > 0);
        int sans = 0, avec = 0;
        for (int h = haut - int(barre * r) - 12; h < haut + 12; ++h) {
            compte.n = 0;
            seule.resize(large, h);
            for (int k = 0; k < 40; ++k)
                QCoreApplication::processEvents();
            QVERIFY2(compte.n < 10, qPrintable(QString("sans fin à %1 x %2").arg(large).arg(h)));
            const bool cachee = seule.viewport()->width() == large;
            QCOMPARE(cachee, seule.verticalScrollBar()->maximum() == 0); // montrée seulement si elle sert
            QCOMPARE(seule.horizontalScrollBar()->maximum(), 0);
            cachee ? ++sans : ++avec;
        }
        QVERIFY(sans > 10 && avec > 5);
        QCOMPARE(seule.rectPage(0).width(), large - 24); // la place ne manque plus : toute la largeur
    }

    void rotation()
    {
        FenetreTest f;
        auto *v = charger(f, pdf("annexe été à 2.pdf"))->vue();
        QTRY_VERIFY(v->pageRendue(0));
        const QSize droit = v->rectPage(0).size();
        QTest::keyClick(&f, Qt::Key_0, Qt::ControlModifier);
        QTRY_VERIFY(v->pageRendue(0));
        for (int q = 0; q < 4; ++q) {
            QCOMPARE(v->rotation(), q);
            QCOMPARE(v->rectPage(0).width() > v->rectPage(0).height(), q % 2 == 1);
            // Le même mot, là où il est affiché, donne le même texte : l'affichage,
            // la souris et la rotation sont d'accord.
            v->chercher("Premiere");
            QTRY_COMPARE(v->nbResultats(), 1);
            QTRY_VERIFY(v->pageRendue(0));
            QTest::qWait(50);
            const QImage i = v->viewport()->grab().toImage().convertToFormat(QImage::Format_RGB32);
            QRect orange;
            bool encre = false;
            for (int y = 0; y < i.height(); ++y)
                for (int x = 0; x < i.width(); ++x) {
                    const QColor c = i.pixelColor(x, y);
                    if (c.red() > 200 && c.blue() < 150 && c.green() > 120 && c.green() < 210)
                        orange |= QRect(x, y, 1, 1);
                }
            QVERIFY(!orange.isEmpty());
            for (int y = orange.top(); y <= orange.bottom(); ++y)
                for (int x = orange.left(); x <= orange.right(); ++x)
                    encre = encre || i.pixelColor(x, y).red() < 170; // noir vu à travers l'orange : environ 130
            QVERIFY(encre);
            QCOMPARE(orange.width() > orange.height(), q % 2 == 0);
            QTest::mouseDClick(v->viewport(), Qt::LeftButton, {}, orange.center());
            QCOMPARE(v->texteSelectionne(), QString("Premiere"));
            v->chercher({});
            QTest::keyClick(&f, Qt::Key_Right, Qt::ControlModifier);
        }
        QTest::keyClick(&f, Qt::Key_W);
        QCOMPARE(v->rectPage(0).size(), droit);
    }

    void messagesDePopplerMuets()
    {
        static int messages;
        messages = 0;
        const auto ancien = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &m) {
            if (m.contains("Error"))
                ++messages;
        });
        {
            FenetreTest f;
            auto *o = charger(f, pdf("lineaire.pdf"));
            o->allerA({2, 0});
            QTest::qWait(200);
            QCOMPARE(o->vue()->infos().nbPages(), 3);
            QVERIFY(o->vue()->pageRendue(2));
        }
        qInstallMessageHandler(ancien);
        QCOMPARE(messages, 0);
    }

    void rechercheDansLePdf()
    {
        FenetreTest f;
        auto *v = charger(f, pdf("principal.pdf"))->vue();
        QSignalSpy fini(v, &PdfVue::rechercheChangee);
        const auto attendre = [&] { return QTest::qWaitFor([&] { return !fini.isEmpty() && fini.last()[0].toBool(); }); };
        v->chercher("rayonnement");
        QVERIFY(attendre());
        QCOMPARE(v->nbResultats(), 4);
        QCOMPARE(v->resultatCourant(), 1);
        v->resultatSuivant(true);
        QCOMPARE(v->resultatCourant(), 2);
        v->resultatSuivant(false);
        v->resultatSuivant(false);
        QCOMPARE(v->resultatCourant(), 4);
        fini.clear();
        v->chercher("reflectance"); // sans accent
        QVERIFY(attendre());
        QCOMPARE(v->nbResultats(), 1);
        fini.clear();
        v->chercher("introuvable");
        QVERIFY(attendre());
        QCOMPARE(v->nbResultats(), 0);
    }

    void selectionEtCopie()
    {
        FenetreTest f;
        auto *v = charger(f, pdf("annexe été à 2.pdf"))->vue();
        QTRY_VERIFY(v->pageRendue(0));
        QTest::qWait(200);
        const QRect r = v->rectPage(0);
        QWidget *w = v->viewport();
        QTest::mousePress(w, Qt::LeftButton, {}, r.topLeft() + QPoint(5, 5));
        QTest::mouseMove(w, r.topLeft() + QPoint(60, 60));
        QTest::mouseMove(w, r.topLeft() + QPoint(r.width() * 3 / 4, r.height() / 4));
        QTest::mouseRelease(w, Qt::LeftButton, {}, r.topLeft() + QPoint(r.width() * 3 / 4, r.height() / 4));
        v->copier();
        QVERIFY2(QApplication::clipboard()->text().contains("Premiere page."), qPrintable(QApplication::clipboard()->text()));
    }

    void repriseDeLecture()
    {
        {
            FenetreTest f;
            auto *o = charger(f, pdf("annexe été à 2.pdf"));
            o->vue()->definirDeuxPages(true);
            o->vue()->definirImpaireGauche(true);
            o->vue()->definirZoom(1.5);
            o->allerA({1, 0.3});
        }
        FenetreTest f;
        auto *o = charger(f, pdf("annexe été à 2.pdf"));
        QCOMPARE(o->vue()->position().page, 1);
        QVERIFY(qAbs(o->vue()->position().decalage - 0.3) < 0.01);
        QVERIFY(qAbs(o->vue()->zoom() - 1.5) < 0.001);
        QCOMPARE(o->vue()->mode(), PdfVue::Libre);
        QVERIFY(o->vue()->deuxPages() && o->vue()->impaireGauche() && o->vue()->continu());
    }

    void motDePasse()
    {
        FenetreTest f;
        f.show();
        auto *o = f.ouvrir(pdf("protege.pdf"));
        const auto saisir = [&](const QString &t) {
            QInputDialog *d = nullptr;
            if (!QTest::qWaitFor([&] { d = o->findChild<QInputDialog *>(); return d && d->isVisible(); }))
                return false;
            d->setTextValue(t);
            d->accept();
            return QTest::qWaitFor([&] { return !o->findChild<QInputDialog *>() || o->findChild<QInputDialog *>() != d; });
        };
        QVERIFY(saisir("faux"));
        QVERIFY(!o->estCharge());
        QVERIFY(saisir("secret"));
        QTRY_VERIFY(o->estCharge());
        QCOMPARE(o->vue()->infos().nbPages(), 3);
    }

    void fichierIllisible()
    {
        const QString c = m_dir.path() + "/faux.pdf";
        QFile x(c);
        QVERIFY(x.open(QIODevice::WriteOnly));
        x.write("pas un pdf");
        x.close();
        FenetreTest f;
        f.show();
        auto *o = f.ouvrir(c);
        QTest::qWait(300);
        QVERIFY(!o->estCharge());
    }

    void rienNEstEcritDansLesLivres()
    {
        const QByteArray avant = empreinte(m_livres);
        {
            FenetreTest f;
            auto *o = charger(f, pdf("principal.pdf"));
            o->allerA({3, 0});
            o->vue()->chercher("rayonnement");
            QTest::qWait(300);
        }
        QCOMPARE(empreinte(m_livres), avant);
        QVERIFY(QFile::exists(Reglages::dossier() + "/lecture.json"));
        QVERIFY(Reglages::dossier().startsWith(m_dir.path())); // jamais les vrais réglages
    }
};

QTEST_MAIN(TestLecteur)
#include "test_lecteur.moc"
