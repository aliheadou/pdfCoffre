#include "interface/Fenetre.h"
#include "interface/Fiches.h"
#include "interface/Theme.h"
#include "interface/OngletPdf.h"
#include "interface/PanneauPdf.h"
#include "interface/Seance.h"
#include "reglages/Session.h"
#include <QInputDialog>
#include <QJsonObject>
#include <QLineEdit>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTreeWidget>
#include <QtTest>

// Un même PDF affiché deux fois dans son onglet.
class TestDouble : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
public:
    ~TestDouble() override { delete &Fiches::instance(); } // avant d'effacer m_dir, où il écrit

private:

    QString pdf(const QString &nom) const { return m_dir.path() + "/livres/" + nom; }
    static QVector<PanneauPdf *> panneaux(OngletPdf *o)
    {
        QVector<PanneauPdf *> r;
        for (int i = 0; i < (o->doubleVue() ? 2 : 1); ++i)
            for (auto *p : o->findChildren<PanneauPdf *>())
                if (p->vue() == o->moitie(i))
                    r << p;
        return r;
    }
    static QToolButton *bouton(QWidget *w, const QString &aide)
    {
        for (auto *b : w->findChildren<QToolButton *>())
            if (b->isVisibleTo(w) && b->toolTip().startsWith(aide))
                return b;
        return nullptr;
    }
    static void cliquer(PdfVue *v, QPoint p = {5, 5}) { QTest::mouseClick(v->viewport(), Qt::LeftButton, {}, p); }
    OngletPdf *ouvrir(Fenetre &f, const QString &chemin) const
    {
        f.resize(1400, 800);
        f.montrerArborescence(false);
        f.show();
        auto *o = f.ouvrir(chemin);
        if (!QTest::qWaitFor([&] { return o->estCharge(); }))
            qFatal("chargement trop long");
        return o;
    }
    static void dedoubler(OngletPdf *o)
    {
        o->basculerDouble();
        if (!QTest::qWaitFor([&] { return o->doubleVue() && o->estCharge(); }))
            qFatal("seconde vue trop longue");
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", (m_dir.path() + "/config").toUtf8());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nulle/part");
        Theme::instance().demarrer(); // avec le style de l'application
        QVERIFY(QDir().mkpath(m_dir.path() + "/livres"));
        for (const char *n : {"principal.pdf", "annexe été à 2.pdf", "protege.pdf"})
            QVERIFY(QFile::copy(QString(DONNEES "/") + n, pdf(n)));
    }

    void ouvrirPuisRevenir()
    {
        Fenetre f;
        auto *autre = ouvrir(f, pdf("annexe été à 2.pdf"));
        auto *o = ouvrir(f, pdf("principal.pdf"));
        o->allerA({1, 0.2});
        QTest::keyClick(&f, Qt::Key_V);
        QVERIFY(o->doubleVue());
        QTRY_VERIFY(o->estCharge());
        QVERIFY(!autre->doubleVue()); // propre à cet onglet
        QCOMPARE(o->moitieActive(), 1);
        for (int i : {0, 1}) {
            QCOMPARE(o->moitie(i)->position().page, 1);
            QCOMPARE(o->moitie(i)->position().decalage, 0.2);
            QTRY_VERIFY(o->moitie(i)->pageRendue(1));
        }
        // Indépendantes.
        o->moitie(1)->allerA({3, 0});
        o->moitie(1)->definirZoom(0.5);
        QCOMPARE(o->moitie(0)->pageCourante(), 1);
        QVERIFY(o->moitie(0)->zoom() != 0.5);
        // Un autre onglet, puis retour : rien n'a bougé.
        f.ouvrir(pdf("annexe été à 2.pdf"));
        QCOMPARE(f.courant(), autre);
        f.ouvrir(pdf("principal.pdf"));
        QVERIFY(o->doubleVue());
        QCOMPARE(o->moitie(1)->pageCourante(), 3);
        // V de nouveau : la moitié active reste.
        QTest::keyClick(&f, Qt::Key_V);
        QVERIFY(!o->doubleVue());
        QCOMPARE(o->vue()->pageCourante(), 3);
        QCOMPARE(o->vue()->zoom(), 0.5);
        QTRY_COMPARE(o->findChildren<PanneauPdf *>().size(), 1); // l'autre est détruite
    }

    void moitieActiveCommandee()
    {
        Fenetre f;
        auto *o = ouvrir(f, pdf("principal.pdf"));
        QVERIFY(QTest::qWaitForWindowActive(&f));
        dedoubler(o);
        const auto p = panneaux(o);
        QVERIFY(o->moitie(1)->hasFocus());
        QTest::keyClick(&f, Qt::Key_N);
        QCOMPARE(o->moitie(0)->pageCourante(), 0);
        QCOMPARE(o->moitie(1)->pageCourante(), 1);
        cliquer(o->moitie(0));
        QCOMPARE(o->moitieActive(), 0);
        QVERIFY(o->moitie(0)->hasFocus());
        QTest::keyClick(&f, Qt::Key_N);
        QTest::keyClick(&f, Qt::Key_N);
        QCOMPARE(o->moitie(0)->pageCourante(), 2);
        QCOMPARE(o->moitie(1)->pageCourante(), 1);
        // Un bouton de l'autre moitié l'active aussi, clavier compris.
        const double z = o->moitie(0)->zoom();
        QTest::mouseClick(bouton(p[1], "Agrandir"), Qt::LeftButton);
        QCOMPARE(o->moitieActive(), 1);
        QVERIFY(o->moitie(1)->hasFocus());
        QCOMPARE(o->moitie(0)->zoom(), z);
        QVERIFY(o->moitie(1)->zoom() > z * 0.9);
        QTest::keyClick(o->moitie(1), Qt::Key_End);
        QCOMPARE(o->moitie(0)->pageCourante(), 2);
        QCOMPARE(o->moitie(1)->pageCourante(), o->vue()->infos().nbPages() - 1);
        // Seule la moitié active porte le trait orange.
        const auto orange = [](PanneauPdf *x) { return x->grab().toImage().pixelColor(50, 1) == Theme::couleurs().accent; };
        QVERIFY(!orange(p[0]) && orange(p[1]));
        cliquer(o->moitie(0));
        QVERIFY(orange(p[0]) && !orange(p[1]));
        // La molette fait défiler sans changer de moitié active.
        const int y = o->moitie(1)->verticalScrollBar()->value();
        QWheelEvent e(QPointF(50, 50), o->moitie(1)->viewport()->mapToGlobal(QPointF(50, 50)), {}, {0, 120}, {}, {}, Qt::NoScrollPhase, false);
        QApplication::sendEvent(o->moitie(1)->viewport(), &e);
        QVERIFY(o->moitie(1)->verticalScrollBar()->value() < y);
        QCOMPARE(o->moitieActive(), 0);
    }

    void croixDeChaqueMoitie()
    {
        Fenetre f;
        auto *o = ouvrir(f, pdf("principal.pdf"));
        auto *sommaire = o->findChild<QTreeWidget *>();
        QVERIFY(sommaire->isVisible());
        QVERIFY(!bouton(o, "Fermer cette moitié"));
        for (const int fermee : {0, 1, 0}) {
            QVERIFY(bouton(o, "Document scindé"));
            dedoubler(o);
            QVERIFY(!bouton(o, "Document scindé"));
            o->moitie(0)->allerA({2, 0});
            o->moitie(1)->allerA({3, 0});
            const auto p = panneaux(o);
            QCOMPARE(p[0]->isAncestorOf(sommaire), true);
            QTest::mouseClick(bouton(p[fermee], "Fermer cette moitié"), Qt::LeftButton);
            QVERIFY(!o->doubleVue());
            QCOMPARE(o->vue()->pageCourante(), fermee == 0 ? 3 : 2);
            QVERIFY(o->vue()->hasFocus());
            // Le sommaire passe à celle qui reste, et marche toujours.
            QTRY_COMPARE(o->findChildren<PanneauPdf *>().size(), 1);
            QVERIFY(panneaux(o)[0]->isAncestorOf(sommaire));
            QVERIFY(sommaire->isVisible());
            QVERIFY(std::abs(sommaire->width() - 289) < 10);
            o->basculerSommaire();
            QVERIFY(!sommaire->isVisible());
            o->basculerSommaire();
            QVERIFY(sommaire->isVisible());
        }
    }

    void sommaireLiensEtHistoriques()
    {
        Fenetre f;
        auto *o = ouvrir(f, pdf("principal.pdf"));
        dedoubler(o);
        auto *sommaire = o->findChild<QTreeWidget *>();
        QTreeWidgetItem *loin = nullptr;
        for (QTreeWidgetItemIterator i(sommaire); *i; ++i)
            loin = *i;
        QVERIFY(loin);
        const auto choisir = [&] {
            sommaire->scrollToItem(loin);
            QTest::mouseClick(sommaire->viewport(), Qt::LeftButton, {}, sommaire->visualItemRect(loin).center());
        };
        choisir(); // il est dans la moitié de gauche, mais commande l'active
        QCOMPARE(o->moitieActive(), 1);
        const int cible = o->moitie(1)->pageCourante();
        QVERIFY(cible > 0);
        QCOMPARE(o->moitie(0)->pageCourante(), 0);
        QCOMPARE(sommaire->currentItem(), loin);
        cliquer(o->moitie(0)); // le sommaire montre où en est la moitié active
        QVERIFY(sommaire->currentItem() != loin);
        choisir();
        QCOMPARE(o->moitie(0)->pageCourante(), cible);
        QTest::keyClick(&f, Qt::Key_Left, Qt::AltModifier);
        QCOMPARE(o->moitie(0)->pageCourante(), 0);
        QCOMPARE(o->moitie(1)->pageCourante(), cible); // son historique est à part
        o->precedent();
        QCOMPARE(o->moitie(1)->pageCourante(), cible);
        // Un lien du PDF n'agit que dans sa moitié.
        PdfLien lien;
        lien.dest.page = 4;
        emit o->moitie(1)->lienActive(lien);
        QCOMPARE(o->moitieActive(), 1);
        QCOMPARE(o->moitie(1)->pageCourante(), 4);
        QCOMPARE(o->moitie(0)->pageCourante(), 0);
    }

    void rechercheSeparee()
    {
        Fenetre f;
        auto *o = ouvrir(f, pdf("principal.pdf"));
        QVERIFY(QTest::qWaitForWindowActive(&f));
        dedoubler(o);
        QTest::keyClick(&f, Qt::Key_F, Qt::ControlModifier);
        auto *champ = qobject_cast<QLineEdit *>(QApplication::focusWidget());
        QVERIFY(champ && panneaux(o)[1]->isAncestorOf(champ));
        QTest::keyClicks(champ, "e");
        QTRY_VERIFY(o->moitie(1)->nbResultats() > 0);
        QCOMPARE(o->moitie(0)->nbResultats(), 0);
        QTest::keyClicks(champ, "v"); // une lettre dans un champ n'est pas un raccourci
        QVERIFY(o->doubleVue());
        QTest::keyClick(champ, Qt::Key_Escape);
        QVERIFY(!champ->isVisible());
    }

    void largeursEgales()
    {
        Fenetre f;
        auto *o = ouvrir(f, pdf("principal.pdf"));
        auto *sommaire = o->findChild<QTreeWidget *>();
        dedoubler(o);
        const auto ecart = [&] { return std::abs(o->moitie(0)->width() - o->moitie(1)->width()); };
        QTRY_VERIFY(ecart() <= 3);
        QVERIFY(std::abs(sommaire->width() - 289) < 10);
        o->basculerSommaire();
        QTRY_VERIFY(ecart() <= 3);
        QVERIFY(o->moitie(0)->width() > 600);
        o->basculerSommaire();
        QTRY_VERIFY(ecart() <= 3);
        QVERIFY(std::abs(sommaire->width() - 289) < 10);
        f.resize(1700, 900);
        QTRY_VERIFY(ecart() <= 3 && o->moitie(0)->width() > 600);
        // La fenêtre peut toujours être rétrécie.
        f.resize(900, 600);
        QTRY_VERIFY(f.width() <= 1000);
    }

    void rechargementDesDeux()
    {
        QVERIFY(QFile::copy(pdf("annexe été à 2.pdf"), pdf("change.pdf")));
        Fenetre f;
        auto *o = ouvrir(f, pdf("change.pdf"));
        const int n = o->vue()->infos().nbPages();
        dedoubler(o);
        QVERIFY(QFile::remove(pdf("change.pdf")));
        QVERIFY(QFile::copy(pdf("principal.pdf"), pdf("change.pdf")));
        QTRY_VERIFY(o->moitie(0)->infos().nbPages() > n && o->moitie(1)->infos().nbPages() > n);
        o->moitie(0)->allerA({2, 0.1});
        o->moitie(1)->allerA({3, 0.3});
        QSignalSpy a(o->moitie(0), &PdfVue::pageChangee), b(o->moitie(1), &PdfVue::pageChangee);
        o->recharger();
        QTRY_VERIFY(!a.isEmpty() && !b.isEmpty());
        QCOMPARE(o->moitie(0)->position(), (PdfVue::Position{2, 0.1}));
        QCOMPARE(o->moitie(1)->position(), (PdfVue::Position{3, 0.3}));
        QVERIFY(o->findChild<QTreeWidget *>()->topLevelItemCount() > 0);
    }

    void reprendreEnDouble()
    {
        Seance::instance().demarrer();
        {
            Fenetre f;
            ouvrir(f, pdf("annexe été à 2.pdf"));
            auto *o = ouvrir(f, pdf("principal.pdf"));
            dedoubler(o);
            o->moitie(0)->allerA({2, 0.1});
            o->moitie(1)->allerA({3, 0.3});
            o->moitie(1)->definirZoom(0.7);
            cliquer(o->moitie(0));
            f.close();
        }
        QCOMPARE(Session::lire().size(), 1);
        QCOMPARE(Session::lire()[0].doubles.keys(), QStringList{pdf("principal.pdf")});
        Seance::instance().demarrer();
        Fenetre f;
        f.show();
        f.reprendre();
        auto *o = f.courant();
        QVERIFY(o && o->chemin() == pdf("principal.pdf"));
        QVERIFY(o->doubleVue());
        QTRY_VERIFY(!o->moitie(0)->infos().tailles.isEmpty() && !o->moitie(1)->infos().tailles.isEmpty());
        QCOMPARE(o->moitieActive(), 0);
        QCOMPARE(o->moitie(0)->position().page, 2);
        QCOMPARE(o->moitie(1)->position().page, 3);
        QCOMPARE(o->moitie(1)->zoom(), 0.7);
        QTRY_VERIFY(std::abs(o->moitie(0)->width() - o->moitie(1)->width()) <= 3);
        QVERIFY(!f.ouvrir(pdf("annexe été à 2.pdf"))->doubleVue());
        f.close();
    }

    void rouvertEnVueSimple()
    {
        Fenetre f;
        auto *o = ouvrir(f, pdf("principal.pdf"));
        dedoubler(o);
        o->moitie(0)->allerA({3, 0});
        o->moitie(1)->allerA({1, 0});
        cliquer(o->moitie(0));
        const int page = o->vue()->pageCourante();
        QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(f.nbOnglets(), 0);
        o = ouvrir(f, pdf("principal.pdf"));
        QVERIFY(!o->doubleVue());
        QCOMPARE(o->vue()->pageCourante(), page);
    }

    void motDePasseDemandeUneFois()
    {
        auto o = std::make_unique<OngletPdf>(pdf("protege.pdf"), std::nullopt);
        o->resize(1200, 700);
        o->restaurerDouble({{"gauche", QJsonObject{{"page", 0}}}, {"droite", QJsonObject{{"page", 1}}}, {"actif", 1}});
        QVERIFY(o->doubleVue()); // avant même d'être lu
        o->show();
        o->charger();
        QInputDialog *d = nullptr;
        QTRY_VERIFY((d = o->findChild<QInputDialog *>()));
        QTest::qWait(150);
        QCOMPARE(o->findChildren<QInputDialog *>().size(), 1);
        d->setTextValue("secret");
        d->accept();
        QTRY_VERIFY(!o->moitie(0)->infos().tailles.isEmpty() && !o->moitie(1)->infos().tailles.isEmpty());
        QCOMPARE(o->moitieActive(), 1);
        QTRY_VERIFY(o->moitie(1)->pageRendue(o->moitie(1)->pageCourante()));
    }

    void bascules()
    {
        // Ouvertures et fermetures rapides, avant la fin des lectures.
        auto o = std::make_unique<OngletPdf>(pdf("principal.pdf"), std::nullopt);
        o->resize(1200, 700);
        o->show();
        o->basculerDouble();
        o->charger();
        for (int i = 0; i < 21; ++i) {
            o->basculerDouble();
            if (i % 5 == 0)
                QTest::qWait(10);
        }
        QTRY_VERIFY(o->estCharge());
        QCOMPARE(o->findChildren<PanneauPdf *>(Qt::FindChildrenRecursively).size() >= 1, true);
        QCOMPARE(o->doubleVue(), false);
        o->basculerDouble();
        o.reset(); // fermé pendant la lecture de la seconde
    }
};

QTEST_MAIN(TestDouble)
#include "test_double.moc"
