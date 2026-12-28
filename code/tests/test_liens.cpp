#include "interface/Fenetre.h"
#include "interface/Onglets.h"
#include "interface/Theme.h"
#include "pdf/Apercu.h"
#include <QMenu>
#include <QPainter>
#include <QPdfWriter>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QtTest>
#include <poppler-qt6.h>

// Les liens vers une autre page du même PDF : aperçu au survol, ouverture en
// à côté ou dans un nouvel onglet.
class TestLiens : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QVector<PdfLien> m_liens; // de la page m_page de principal.pdf ; le premier est interne, le deuxième une adresse
    int m_page = -1;

    static void montrer(Fenetre &f)
    {
        f.resize(1200, 800);
        f.show();
        f.activateWindow();
        if (!QTest::qWaitForWindowActive(&f))
            qFatal("fenêtre inactive");
    }
    // Le PDF ouvert à la page des liens, entière.
    OngletPdf *ouvrir(Fenetre &f)
    {
        auto *o = f.ouvrir(QStringLiteral(DONNEES "/principal.pdf"));
        if (!QTest::qWaitFor([&] { return o->estCharge(); }))
            qFatal("PDF non lu");
        QTest::qWait(100); // le sommaire prend sa place
        o->vue()->definirMode(PdfVue::PageEntiere);
        o->allerA({m_page, 0});
        QTest::qWait(250); // la vue lit ses liens
        return o;
    }
    QPoint ou(const PdfVue *v, int i) const
    {
        const QRect r = v->rectPage(m_page);
        return r.topLeft() + QPointF(m_liens[i].zone.center().x() * r.width(), m_liens[i].zone.center().y() * r.height()).toPoint();
    }
    int visee() const { return m_liens[0].dest.page; }
    static void molette(QWidget *w, const QPoint &p) { QTest::mouseClick(w, Qt::MiddleButton, {}, p); }
    static QStringList clicDroit(QWidget *vue, const QPoint &p, const QString &choix)
    {
        auto *w = vue->window();
        QTest::mousePress(w->windowHandle(), Qt::RightButton, {}, vue->mapTo(w, p));
        QTest::mouseRelease(w->windowHandle(), Qt::RightButton, {}, vue->mapTo(w, p));
        QTest::qWait(30);
        auto *m = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if (!m)
            return {};
        QStringList r;
        QAction *a = nullptr;
        for (auto *x : m->actions()) {
            r << (x->isChecked() ? "x " : x->isEnabled() ? "" : "- ") + x->text();
            if (x->isEnabled() && x->text().startsWith(choix)) // un clic sur une entrée grisée ne ferme pas le menu
                a = x;
        }
        if (a)
            QTest::mouseClick(m, Qt::LeftButton, {}, m->actionGeometry(a).center());
        else
            m->close();
        QTest::qWait(30);
        return r;
    }

private slots:
    void initTestCase()
    {
        qputenv("XDG_CONFIG_HOME", m_dir.path().toUtf8());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nulle/part");
        Theme::instance().demarrer();
        PdfTravail lecteur;
        connect(&lecteur, &PdfTravail::charge, this, [&](const PdfInfos &infos) { lecteur.demanderLiens(m_page = infos.sommaire[1].dest.page); });
        connect(&lecteur, &PdfTravail::liensPrets, this, [&](int, const QVector<PdfLien> &l) { m_liens = l; });
        lecteur.charger(QStringLiteral(DONNEES "/principal.pdf"));
        QTRY_COMPARE(m_liens.size(), 6);
        QVERIFY(m_liens[0].genre == PdfLien::Interne && visee() > m_page);
    }

    void enDoubleVue()
    {
        Fenetre f;
        montrer(f);
        auto *o = ouvrir(f);
        clicDroit(o->vue()->viewport(), ou(o->vue(), 0), "Ouvrir à côté");
        QVERIFY(o->doubleVue());
        QCOMPARE(o->moitieActive(), 1);
        QTRY_COMPARE(o->moitie(1)->pageCourante(), visee());
        QCOMPARE(o->moitie(0)->pageCourante(), m_page); // la page du lien reste visible
        QCOMPARE(f.nbOnglets(), 1);
    }

    void nouvelOnglet()
    {
        Fenetre f;
        montrer(f);
        auto *o = ouvrir(f);
        f.ouvrir(QStringLiteral(DONNEES "/lineaire.pdf"));
        f.ouvrir(o->chemin());
        QCOMPARE(f.courant(), static_cast<Onglet *>(o));
        QTest::qWait(200);
        clicDroit(o->vue()->viewport(), ou(o->vue(), 0), "Ouvrir dans un nouvel onglet");
        QCOMPARE(f.nbOnglets(), 3);
        auto *n = qobject_cast<OngletPdf *>(f.courant());
        QVERIFY(n && n != o && n->chemin() == o->chemin());
        QTRY_VERIFY(n->estCharge());
        QTRY_COMPARE(n->vue()->pageCourante(), visee());
        QCOMPARE(o->vue()->pageCourante(), m_page);
        Onglets *barre = nullptr;
        for (auto *b : f.findChildren<Onglets *>())
            if (b->indexOf(n) >= 0)
                barre = b;
        QVERIFY(barre);
        QCOMPARE(barre->indexOf(n), barre->indexOf(o) + 1); // juste à sa droite
    }

    void clicMolette()
    {
        Fenetre f;
        montrer(f);
        auto *o = ouvrir(f);
        molette(o->vue()->viewport(), {5, 5}); // pas sur un lien
        QVERIFY(!o->doubleVue());
        molette(o->vue()->viewport(), ou(o->vue(), 0));
        QVERIFY(o->doubleVue());
        QTRY_COMPARE(o->moitie(1)->pageCourante(), visee());
        // De nouveau : dans la moitié d'en face, sans en ajouter ; elle garde où revenir.
        o->moitie(1)->bordDocument(true);
        QTest::qWait(250);
        molette(o->moitie(0)->viewport(), ou(o->moitie(0), 0));
        QTRY_COMPARE(o->moitie(1)->pageCourante(), visee());
        QCOMPARE(o->colonnes(), 2);
        QCOMPARE(o->moitie(0)->pageCourante(), m_page);
        QVERIFY(o->aPrecedent());
        o->precedent();
        QTRY_COMPARE(o->moitie(1)->pageCourante(), 0);
    }

    void depuisLeSommaire()
    {
        Fenetre f;
        montrer(f);
        auto *o = ouvrir(f);
        auto *s = o->findChild<QTreeWidget *>();
        QTRY_VERIFY(s->isVisible());
        const auto place = [&](const char *nom) {
            const auto l = s->findItems(QString::fromUtf8(nom), Qt::MatchContains | Qt::MatchRecursive);
            if (l.isEmpty())
                qFatal("titre absent");
            s->scrollToItem(l.first());
            return s->visualItemRect(l.first()).center();
        };
        molette(s->viewport(), place("Deuxième chapitre"));
        QVERIFY(o->doubleVue());
        QTRY_COMPARE(o->moitie(1)->pageCourante(), visee());
        QCOMPARE(o->moitie(0)->pageCourante(), m_page);
        QTest::qWait(100);
        const QStringList menu = clicDroit(s->viewport(), place("Deuxième chapitre"), "Ouvrir dans un nouvel onglet");
        QVERIFY(menu.contains("Ouvrir à côté\tClic molette"));
        QCOMPARE(f.nbOnglets(), 2);
        auto *n = qobject_cast<OngletPdf *>(f.courant());
        QVERIFY(n != o);
        QTRY_VERIFY(n->estCharge());
        QTRY_COMPARE(n->vue()->pageCourante(), visee());
    }

    void apercuAuSurvol()
    {
        Fenetre f;
        montrer(f);
        auto *o = ouvrir(f);
        auto *v = o->vue();
        auto *a = v->findChild<Apercu *>();
        const auto survoler = [&](const QPoint &p) {
            QTest::mouseMove(v->viewport(), p + QPoint(0, 1));
            QTest::mouseMove(v->viewport(), p);
        };
        survoler(ou(v, 0));
        QVERIFY(!a->isVisible()); // après un court délai
        QTRY_VERIFY(a->isVisible());
        QCOMPARE(a->titre(), "Page " + v->infos().etiquettes[visee()]);
        QVERIFY(!a->image().isNull());
        QVERIFY(a->image().deviceIndependentSize().width() <= DemandeApercu::MAX.width() && a->image().deviceIndependentSize().height() <= DemandeApercu::MAX.height());
        QCOMPARE(v->pageCourante(), m_page);
        survoler({5, 5});
        QVERIFY(!a->isVisible());
        survoler(ou(v, 1)); // une adresse : pas d'aperçu
        QTest::qWait(500);
        QVERIFY(!a->isVisible());
        survoler(ou(v, 0));
        QTRY_VERIFY(a->isVisible());
        v->changerPage(1); // au clavier, sans bouger la souris
        QVERIFY(!a->isVisible());
        v->changerPage(-1);
        QTest::qWait(200);
        survoler({5, 5});
        survoler(ou(v, 0));
        survoler({5, 5}); // reparti avant le délai
        QTest::qWait(500);
        QVERIFY(!a->isVisible());
    }

    void placeDeLApercu()
    {
        const QRect ecran(0, 0, 1000, 800);
        const QSize t(300, 150);
        const auto place = [&](const QRect &lien) { return QRect(Apercu::place(lien, t, ecran), t); };
        for (const QRect &lien : {QRect(500, 300, 40, 12), QRect(500, 760, 40, 12), QRect(0, 10, 20, 12), QRect(980, 780, 20, 12)}) {
            QVERIFY(ecran.contains(place(lien)));
            QVERIFY(!place(lien).intersects(lien));
        }
        QVERIFY(place({500, 300, 40, 12}).top() > 300); // dessous, si la place y est
        QVERIFY(place({500, 760, 40, 12}).bottom() < 760);
    }

    // Une seule colonne dans une page qui en a deux, et les couleurs de la page.
    void imageDeLApercu()
    {
        const QString chemin = m_dir.path() + "/colonnes.pdf";
        {
            QPdfWriter w(chemin);
            w.setResolution(72);
            w.setPageSize(QPageSize(QPageSize::A4));
            w.setPageMargins({0, 0, 0, 0});
            QPainter g(&w);
            for (int y = 60; y < 780; y += 14) {
                g.fillRect(50, y, 235, 9, Qt::black);
                g.fillRect(310, y, 235, 9, Qt::red);
            }
        }
        const auto doc = Poppler::Document::load(chemin);
        QVERIFY(doc);
        const auto compter = [](const QImage &i, auto &&est) {
            int n = 0;
            for (int y = 0; y < i.height(); ++y)
                for (int x = 0; x < i.width(); ++x)
                    n += est(i.pixelColor(x, y));
            return n;
        };
        const auto rouge = [](const QColor &c) { return c.red() > 200 && c.green() < 60; };
        const auto noir = [](const QColor &c) { return c.lightness() < 40; };
        DemandeApercu d;
        d.dest = {0, 0.5, {}, 50 / 595.0};
        const QImage gauche = dessinerApercu(*doc, d);
        QVERIFY(!gauche.isNull());
        QVERIFY(compter(gauche, noir) > 1000);
        QCOMPARE(compter(gauche, rouge), 0);
        d.dest.gauche = 310 / 595.0;
        const QImage droite = dessinerApercu(*doc, d);
        QVERIFY(compter(droite, rouge) > 1000);
        QCOMPARE(compter(droite, noir), 0);
        d.dest.gauche = 50 / 595.0;
        d.inverse = true;
        const QImage sombre = dessinerApercu(*doc, d);
        QCOMPARE(sombre.size(), gauche.size());
        QVERIFY(compter(sombre, noir) > 1000 && sombre.pixelColor(0, sombre.height() / 2) != gauche.pixelColor(0, gauche.height() / 2));
        d.inverse = false;
        d.finesse = 2;
        QVERIFY(dessinerApercu(*doc, d).width() > gauche.width() * 3 / 2);
        d.dest.page = 7;
        QVERIFY(dessinerApercu(*doc, d).isNull()); // page absente
    }

    void pagesImpairesAGauche()
    {
        Fenetre f;
        montrer(f);
        auto *o = ouvrir(f);
        auto *v = o->vue();
        const QPoint vide(5, 5);
        QVERIFY(clicDroit(v->viewport(), vide, "Pages impaires à gauche").contains("- Pages impaires à gauche\tO"));
        QVERIFY(!v->impaireGauche());
        v->definirDeuxPages(true);
        QVERIFY(clicDroit(v->viewport(), vide, "Pages impaires à gauche").contains("Pages impaires à gauche\tO"));
        QVERIFY(v->impaireGauche());
        QVERIFY(clicDroit(v->viewport(), vide, "Pages impaires à gauche").contains("x Pages impaires à gauche\tO"));
        QVERIFY(!v->impaireGauche());
        QTest::keyClick(v, Qt::Key_O);
        QVERIFY(v->impaireGauche());
        v->bordDocument(true);
        QTRY_VERIFY(v->rectPage(0).right() < v->rectPage(1).left()); // la 1 à gauche de la 2
        QCOMPARE(v->rectPage(0).top(), v->rectPage(1).top());
    }
};

QTEST_MAIN(TestLiens)
#include "test_liens.moc"
