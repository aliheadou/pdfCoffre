#include "interface/Accueil.h"
#include "interface/Arborescence.h"
#include "interface/Fenetre.h"
#include "interface/Fiches.h"
#include "interface/Icones.h"
#include "interface/Theme.h"
#include "pdf/Teintes.h"
#include "reglages/Fichier.h"
#include <QDBusConnection>
#include <QMenu>
#include <QProcess>
#include <QPushButton>
#include <QTabBar>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTreeWidget>
#include <QtTest>
#include <csignal>
#include <sys/prctl.h>

// Faux bureau : publie le réglage clair ou sombre, comme Ubuntu.
class Bureau : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Settings")
public:
    int delai = 0; // ms avant de répondre
public slots:
    QDBusVariant Read(const QString &, const QString &)
    {
        QThread::msleep(delai);
        return QDBusVariant(QVariant::fromValue(QDBusVariant(1u)));
    }
signals:
    void SettingChanged(const QString &groupe, const QString &cle, const QDBusVariant &valeur);
};

class TestApparence : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
public:
    ~TestApparence() override { delete &Fiches::instance(); } // avant d'effacer m_dir, où il écrit

private:
    const QString PDF = QString(DONNEES) + "/principal.pdf", AUTRE = QString(DONNEES) + "/annexe été à 2.pdf";

    static QColor inverse(const QColor &c)
    {
        QImage i(3, 2, QImage::Format_ARGB32_Premultiplied);
        i.fill(c);
        inverserClarte(i);
        return i.pixelColor(2, 1);
    }
    static double clarte(const QColor &c) { return (0.299 * c.red() + 0.587 * c.green() + 0.114 * c.blue()) / 255; }
    static QColor fondDePage(OngletPdf *o) // coin de la première page visible
    {
        auto *v = o->vue();
        const QRect r = v->rectPage(v->pageCourante()) & v->viewport()->rect();
        return v->viewport()->grab().toImage().pixelColor(r.center().x(), r.bottom() - 4);
    }
    // Part de pixels plus clairs que la moitié, sur la page visible.
    static double partClaire(OngletPdf *o)
    {
        auto *v = o->vue();
        const QImage i = v->viewport()->grab(v->rectPage(v->pageCourante()) & v->viewport()->rect()).toImage();
        int n = 0;
        for (int y = 0; y < i.height(); ++y)
            for (int x = 0; x < i.width(); ++x)
                n += qGray(i.pixel(x, y)) > 127;
        return double(n) / (i.width() * i.height());
    }
    // Éléments restés avec les couleurs d'avant.
    static QStringList retardataires(const Fenetre &f)
    {
        QStringList r;
        const QPalette bonne = QApplication::palette();
        for (const auto *w : f.findChildren<QWidget *>())
            for (const auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText, QPalette::Base, QPalette::Window})
                if (w->palette().color(QPalette::Active, role) != bonne.color(QPalette::Active, role)) {
                    r << QString("%1 dans %2").arg(w->metaObject()->className(), w->parentWidget()->metaObject()->className());
                    break;
                }
        return r;
    }
    static double clarteIcone(const QIcon &ic)
    {
        const QImage i = ic.pixmap(36, 36).toImage();
        double s = 0;
        int n = 0;
        for (int y = 0; y < i.height(); ++y)
            for (int x = 0; x < i.width(); ++x)
                if (i.pixelColor(x, y).alpha() > 200) {
                    s += clarte(i.pixelColor(x, y));
                    ++n;
                }
        return n ? s / n : -1;
    }

    static void suivre(int delai)
    {
        // Un bus D-Bus privé, et le faux bureau dans son propre fil.
        // Il s'arrête avec l'essai, même interrompu, et sa prise disparaît avec le dossier.
        QTemporaryDir prise;
        QProcess bus;
        bus.setChildProcessModifier([] { prctl(PR_SET_PDEATHSIG, SIGKILL); });
        bus.start("dbus-daemon", {"--session", "--nofork", "--print-address", "--address=unix:dir=" + prise.path()});
        if (!bus.waitForStarted() || !bus.waitForReadyRead(3000))
            QSKIP("dbus-daemon absent");
        const QByteArray adresse = bus.readLine().trimmed();
        qputenv("DBUS_SESSION_BUS_ADDRESS", adresse);
        QThread fil;
        Bureau bureau;
        bureau.delai = delai;
        {
            QDBusConnection c = QDBusConnection::connectToBus(QString::fromLatin1(adresse), "bureau");
            QVERIFY(c.registerObject("/org/freedesktop/portal/desktop", &bureau, QDBusConnection::ExportAllContents));
            QVERIFY(c.registerService("org.freedesktop.portal.Desktop"));
        }
        bureau.moveToThread(&fil);
        fil.start();
        Theme &t = Theme::instance();
        t.demarrer();
        QCOMPARE(t.sombre(), delai == 0); // dès le lancement, si le bureau répond vite
        QTRY_VERIFY(t.sombre());
        const auto changer = [&](const QString &groupe, uint v) {
            QMetaObject::invokeMethod(&bureau, [&bureau, groupe, v] { emit bureau.SettingChanged(groupe, "color-scheme", QDBusVariant(v)); });
        };
        changer("org.freedesktop.appearance", 2);
        QTRY_VERIFY(!t.sombre());
        changer("org.gnome.autre", 1); // sans rapport
        QTest::qWait(100);
        QVERIFY(!t.sombre());
        changer("org.freedesktop.appearance", 1);
        QTRY_VERIFY(t.sombre());
        t.definirInterface(Theme::Claire); // choix explicite : Ubuntu n'y change rien
        changer("org.freedesktop.appearance", 0);
        changer("org.freedesktop.appearance", 1);
        QTest::qWait(100);
        QVERIFY(!t.sombre());
        fil.quit();
        fil.wait();
        QDBusConnection::disconnectFromBus("bureau");
        bus.kill();
        bus.waitForFinished();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", (m_dir.path() + "/config").toUtf8());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nulle/part"); // sans dépendre du bureau
    }
    void init()
    {
        QDir(Reglages::dossier()).removeRecursively();
        if (!QByteArray(QTest::currentTestFunction()).startsWith("suitUbuntu"))
            Theme::instance().demarrer();
    }

    void suitUbuntu()
    {
        suivre(0);
    }
    void suitUbuntuLent()
    {
        suivre(700);
    }

    void teintesGardees()
    {
        QCOMPARE(inverse(Qt::white), QColor(Qt::black));
        QCOMPARE(inverse(Qt::black), QColor(Qt::white));
        QCOMPARE(inverse(QColor(200, 200, 200)), QColor(55, 55, 55));
        for (const QColor &c : {QColor(255, 0, 0), QColor(0, 0, 255), QColor(0, 128, 0), QColor(255, 255, 0), QColor(120, 40, 160), QColor(255, 200, 150),
                                QColor(10, 60, 90)}) {
            const QColor i = inverse(c);
            const int ecart = std::abs(i.hslHue() - c.hslHue());
            QVERIFY2(std::min(ecart, 360 - ecart) <= 3, qPrintable(c.name() + " -> " + i.name()));
        }
        // Lisibles sur fond noir : un bleu de lien éclairci, un surlignage jaune assombri.
        QVERIFY(clarte(inverse(QColor(0, 0, 255))) > 0.4);
        QVERIFY(clarte(inverse(QColor(0, 0, 139))) > 0.4);
        QVERIFY(clarte(inverse(QColor(255, 255, 0))) < 0.6);
        // Aucune couleur ne déborde, et ce qui est foncé devient clair.
        for (int r = 0; r < 256; r += 15)
            for (int v = 0; v < 256; v += 15)
                for (int b = 0; b < 256; b += 15) {
                    const QColor c(r, v, b), i = inverse(c);
                    QVERIFY(i.alpha() == 255);
                    if (clarte(c) < 0.2)
                        QVERIFY2(clarte(i) > 0.4, qPrintable(c.name() + " -> " + i.name()));
                    if (clarte(c) > 0.9)
                        QVERIFY2(clarte(i) < 0.6, qPrintable(c.name() + " -> " + i.name()));
                }
    }

    void reglagesMemorises()
    {
        Theme &t = Theme::instance();
        QCOMPARE(t.reglage(), Theme::Ubuntu);
        QVERIFY(!t.sombre() && !t.pagesInversees());
        t.definirInterface(Theme::Sombre);
        t.definirPagesInversees(true);
        t.demarrer(); // comme au lancement suivant
        QCOMPARE(t.reglage(), Theme::Sombre);
        QVERIFY(t.sombre() && t.pagesInversees());
        // Indépendants : l'un ne change pas l'autre.
        t.definirInterface(Theme::Claire);
        QVERIFY(!t.sombre() && t.pagesInversees());
        t.definirPagesInversees(false);
        t.definirInterface(Theme::Sombre);
        QVERIFY(t.sombre() && !t.pagesInversees());
        // Comme Ubuntu : suit le bureau ; les choix explicites n'en dépendent pas.
        t.definirUbuntu(true);
        t.definirInterface(Theme::Claire);
        QVERIFY(!t.sombre());
        t.definirInterface(Theme::Ubuntu);
        QVERIFY(t.sombre());
        t.demarrer(); // bureau injoignable : dernière valeur connue
        QVERIFY(t.sombre());
        t.definirUbuntu(false);
        QVERIFY(!t.sombre());
        // Réglage illisible : comme Ubuntu.
        Reglages::modifier("affichage.json", [](QJsonObject &o) { o[u"interface"] = "violette"; });
        t.demarrer();
        QCOMPARE(t.reglage(), Theme::Ubuntu);
    }

    void interfaceSombre()
    {
        Fenetre f;
        f.resize(1000, 700);
        f.show();
        const QIcon maison = icone("accueil");
        QVERIFY(clarteIcone(maison) < 0.45);
        QVERIFY(clarte(f.accueil()->grab().toImage().pixelColor(3, 3)) > 0.8);
        Coffre c;
        c.nom = "Essai";
        c.dossiers = {DONNEES};
        Coffres::enregistrer(c);
        Theme::instance().definirInterface(Theme::Sombre);
        QTRY_VERIFY(clarte(f.accueil()->grab().toImage().pixelColor(3, 3)) < 0.3);
        f.definirCoffre(c);
        auto *a = f.arborescence()->arbre();
        QTRY_VERIFY(a->topLevelItem(0)->childCount() > 2);
        auto *o = f.ouvrir(PDF);
        QTRY_VERIFY(o->estCharge() && o->vue()->pageRendue(0));
        QVERIFY(clarteIcone(maison) > 0.55); // la même icône, sans la recréer
        QTRY_COMPARE(retardataires(f), QStringList());
        QVERIFY(clarte(a->viewport()->grab().toImage().pixelColor(a->viewport()->width() - 3, a->viewport()->height() - 3)) < 0.3);
        // Le texte d'un élément est clair, celui du type atténué.
        const QImage ligne = a->viewport()->grab(a->visualItemRect(a->topLevelItem(0)->child(0))).toImage();
        double max = 0, maxType = 0;
        for (int y = 0; y < ligne.height(); ++y)
            for (int x = 0; x < ligne.width(); ++x)
                (x < ligne.width() - 48 ? max : maxType) = std::max(x < ligne.width() - 48 ? max : maxType, clarte(ligne.pixelColor(x, y)));
        QVERIFY2(max > 0.75 && maxType > 0.3 && maxType < max, qPrintable(QString("%1 %2").arg(max).arg(maxType)));
        // Les pages ne changent pas.
        QCOMPARE(fondDePage(o), QColor(Qt::white));
        // Retour au clair, puis de nouveau au sombre, fenêtre et PDF ouverts.
        Theme::instance().definirInterface(Theme::Claire);
        QTRY_COMPARE(retardataires(f), QStringList());
        Theme::instance().definirInterface(Theme::Sombre);
        QTRY_COMPARE(retardataires(f), QStringList());
        Theme::instance().definirInterface(Theme::Claire);
        QVERIFY(clarteIcone(maison) < 0.45);
        QTRY_VERIFY(clarte(a->viewport()->grab().toImage().pixelColor(a->viewport()->width() - 3, a->viewport()->height() - 3)) > 0.9);
    }

    void pagesInversees()
    {
        Fenetre f, g;
        for (auto *x : {&f, &g}) {
            x->resize(1000, 800);
            x->show();
        }
        auto *o = f.ouvrir(PDF);
        QTRY_VERIFY(o->estCharge() && o->vue()->pageRendue(0));
        auto *p = f.ouvrir(AUTRE);
        QTRY_VERIFY(p->estCharge());
        f.ouvrir(PDF);
        auto *q = g.ouvrir(AUTRE);
        QTRY_VERIFY(q->estCharge() && q->vue()->pageRendue(0));
        QTRY_VERIFY(partClaire(o) > 0.95);
        o->allerA({2, 0.25});
        const auto avant = o->position();
        const QColor bouton = f.palette().color(QPalette::Window);

        f.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&f));
        QTest::keyClick(&f, Qt::Key_I, Qt::ControlModifier);
        QVERIFY(Theme::instance().pagesInversees());
        QTRY_VERIFY(partClaire(o) < 0.05);
        QCOMPARE(fondDePage(o), QColor(Qt::black));
        QTRY_VERIFY(partClaire(o) > 0); // le texte, lui, est clair
        QVERIFY(partClaire(o) < 0.05);
        QTRY_VERIFY(partClaire(q) < 0.05); // l'autre fenêtre aussi
        QCOMPARE(o->position().page, avant.page);
        QCOMPARE(o->position().decalage, avant.decalage);
        QCOMPARE(f.palette().color(QPalette::Window), bouton); // l'interface ne change pas
        // Onglet resté derrière, et PDF ouvert ensuite.
        f.ouvrir(AUTRE);
        QTRY_VERIFY(partClaire(p) < 0.05);
        auto *r = g.ouvrir(PDF);
        // Jamais de page blanche en attendant le rendu.
        QTRY_VERIFY(r->estCharge());
        r->vue()->definirZoom(3);
        r->allerA({4, 0});
        QCOMPARE(fondDePage(r), QColor(Qt::black));
        QTRY_VERIFY(r->vue()->pageRendue(4));
        QCOMPARE(fondDePage(r), QColor(Qt::black));

        // Retour, par le bouton de la barre.
        QToolButton *b = nullptr;
        for (auto *x : r->findChildren<QToolButton *>())
            if (x->toolTip().contains("Ctrl+I"))
                b = x;
        QVERIFY(b && b->isChecked());
        QTest::mouseClick(b, Qt::LeftButton);
        QVERIFY(!b->isChecked() && !Theme::instance().pagesInversees());
        QTRY_VERIFY(partClaire(r) > 0.9);
        QTRY_VERIFY(partClaire(p) > 0.9);
    }

    void inversionEtZoomTresFort()
    {
        // Au-delà d'une certaine taille, seule la zone visible est rendue.
        Fenetre f;
        f.resize(900, 700);
        f.show();
        auto *o = f.ouvrir(PDF);
        QTRY_VERIFY(o->estCharge());
        o->vue()->definirZoom(7);
        QTRY_VERIFY(o->vue()->pageRendue(0));
        for (int k = 0; k < 6; ++k) { // bascules rapides : le dernier état l'emporte
            Theme::instance().definirPagesInversees(k % 2 == 0);
            QTest::qWait(k * 3);
        }
        QVERIFY(!Theme::instance().pagesInversees());
        QTRY_VERIFY(partClaire(o) > 0.9);
        Theme::instance().definirPagesInversees(true);
        QTRY_VERIFY(partClaire(o) < 0.1);
        QVERIFY(o->vue()->memoireImages() < 300 * 1024 * 1024);
    }

    void menuApparence()
    {
        Fenetre f;
        f.show();
        auto &t = Theme::instance();
        for (QWidget *ou : {static_cast<QWidget *>(f.accueil()), static_cast<QWidget *>(&f)}) {
            QMenu *m = nullptr;
            for (auto *b : ou->findChildren<QToolButton *>())
                if (b->toolTip().startsWith("Apparence") && (ou != &f || !f.accueil()->isAncestorOf(b)))
                    m = b->menu();
            QVERIFY(m);
            const auto entree = [m](const QString &debut) {
                emit m->aboutToShow();
                for (auto *a : m->actions())
                    if (!a->isSeparator() && a->text().startsWith(debut))
                        return a;
                return static_cast<QAction *>(nullptr);
            };
            entree("Sombre")->trigger();
            QVERIFY(t.sombre() && entree("Sombre")->isChecked() && !entree("Claire")->isChecked());
            entree("Inversées")->trigger();
            QVERIFY(t.pagesInversees() && entree("Inversées")->isChecked());
            entree("Inversées")->trigger();
            QVERIFY(!t.pagesInversees());
            QVERIFY(!entree("Longueur de ligne lisible")->isChecked());
            entree("Longueur de ligne lisible")->trigger();
            QVERIFY(t.ligneLisible() && entree("Longueur de ligne lisible")->isChecked());
            QVERIFY(Reglages::lire("affichage.json")[u"ligneLisible"].toBool());
            entree("Longueur de ligne lisible")->trigger();
            QVERIFY(!t.ligneLisible());
            entree("Comme Ubuntu")->trigger();
            QCOMPARE(t.reglage(), Theme::Ubuntu);
        }
    }
};

QTEST_MAIN(TestApparence)
#include "test_apparence.moc"
