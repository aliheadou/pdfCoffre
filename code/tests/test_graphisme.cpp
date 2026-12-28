#include "interface/Arborescence.h"
#include "interface/Fenetre.h"
#include "interface/Fiches.h"
#include "interface/ListeArbre.h"
#include "interface/Seance.h"
#include "interface/OngletPdf.h"
#include "interface/Theme.h"
#include "pdf/Vignettes.h"
#include "reglages/Fichier.h"
#include "reglages/Lecture.h"
#include <QMenuBar>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QScrollBar>
#include <QSplitter>
#include <QTabBar>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtTest>

// Interface : disposition, couvertures et avancement.
class TestGraphisme : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
public:
    ~TestGraphisme() override { delete &Fiches::instance(); } // avant d'effacer m_dir, où il écrit

private:

    QString d(const QString &nom) const { return m_dir.path() + "/livres/" + nom; }
    void copier(const QString &nom, const char *modele = "principal.pdf") const
    {
        QVERIFY(QDir().mkpath(QFileInfo(d(nom)).path()));
        QFile::remove(d(nom));
        QVERIFY(QFile::copy(QString(DONNEES "/") + modele, d(nom)));
    }
    static Coffre coffre(const QStringList &dossiers)
    {
        Coffre c;
        c.nom = "Essai";
        c.dossiers = dossiers;
        Coffres::enregistrer(c);
        return c;
    }
    static void montrer(Fenetre &f, const Coffre &c)
    {
        f.resize(1200, 800);
        f.show();
        f.definirCoffre(c);
        QTRY_VERIFY(f.arborescence()->arbre()->topLevelItem(0)->childCount() > 0);
        QVERIFY(QTest::qWaitForWindowActive(&f));
    }
    static QTreeWidgetItem *element(const Fenetre &f, const QString &nom)
    {
        const auto l = f.arborescence()->arbre()->findItems(nom, Qt::MatchExactly | Qt::MatchRecursive);
        return l.isEmpty() ? nullptr : l.first();
    }
    static QToolButton *bouton(const QWidget &f, const QString &aide)
    {
        for (auto *b : f.findChildren<QToolButton *>())
            if (b->toolTip().startsWith(aide) && b->isVisible())
                return b;
        return nullptr;
    }
    static QRect place(const QWidget *w, const Fenetre &f) { return {w->mapTo(&f, QPoint()), w->size()}; }
    static int pixels(const QImage &i, const QColor &c)
    {
        int n = 0;
        for (int y = 0; y < i.height(); ++y)
            for (int x = 0; x < i.width(); ++x)
                n += i.pixelColor(x, y) == c;
        return n;
    }
    // Longueur orange de la ligne d'un PDF : sa barre d'avancement.
    static int avancement(const Fenetre &f, const QString &nom)
    {
        auto *a = f.arborescence()->arbre();
        const QImage i = a->viewport()->grab(a->visualItemRect(element(f, nom))).toImage();
        int plus = 0;
        for (int y = 0; y < i.height(); ++y) {
            int n = 0;
            for (int x = 0; x < i.width(); ++x)
                n += i.pixelColor(x, y) == Theme::couleurs().accent;
            plus = std::max(plus, n);
        }
        return plus;
    }
    static QByteArray empreinte(const QString &dossier) // noms, dates et contenu
    {
        QStringList l;
        for (QDirIterator i(dossier, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories); i.hasNext();)
            l << i.next();
        l.sort();
        QCryptographicHash h(QCryptographicHash::Sha256);
        for (const QString &c : l) {
            const QFileInfo f(c);
            h.addData((c + QString::number(f.lastModified().toMSecsSinceEpoch())).toUtf8());
            if (QFile x(c); f.isFile() && x.open(QIODevice::ReadOnly))
                h.addData(x.readAll());
        }
        return h.result();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", (m_dir.path() + "/config").toUtf8());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nulle/part");
        copier("Optique.pdf");
        copier("Radar/Speckle.pdf");
        copier("Radar/Annexe.pdf", "annexe été à 2.pdf");
        QFile f(d("Radar/Catalogue.md"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("# Catalogue\n");
        Theme::instance().demarrer();
    }

    void iconesSelonArborescence()
    {
        Fenetre f;
        montrer(f, coffre({d({})}));
        f.ouvrir(d("Optique.pdf"));
        auto *barre = f.findChild<QTabWidget *>("gauche")->tabBar();
        const auto *gauche = f.arborescence();
        const auto ouvrir = [&] { return bouton(f, "Ouvrir"); };
        const auto haut = [&] { return f.menuBar()->isVisible() ? f.menuBar()->height() : 0; };
        const auto enHaut = [&] { // au-dessus de l'arborescence, tout en haut ou sous la barre de menu ; les onglets à côté
            const QRect o = place(ouvrir(), f), a = place(gauche, f), t = place(barre, f);
            return gauche->isVisible() && o.top() == haut() + 7 && o.bottom() < a.top() && o.right() <= a.right() && t.left() > a.right() && t.top() == haut() && t.height() == 44;
        };
        const auto aCote = [&] { // à gauche des onglets, sur la même rangée
            const QRect o = place(ouvrir(), f), t = place(barre, f);
            return !gauche->isVisible() && o.top() == haut() + 7 && o.right() < t.left() && t.top() == haut() && t.right() > f.width() - 10;
        };
        QTRY_VERIFY(enHaut());
        for (int i = 0; i < 2; ++i) {
            f.montrerArborescence(false);
            QTRY_VERIFY(aCote());
            f.montrerArborescence(true);
            QTRY_VERIFY(enHaut());
            Theme::instance().definirBarreMenu(i == 1); // cachée, puis montrée
            QTRY_VERIFY(enHaut() && f.menuBar()->isVisible() == (i == 1));
        }
        // En plein écran, il ne reste que le PDF ; au retour, tout reprend sa place.
        for (const bool arbre : {true, false}) {
            f.montrerArborescence(arbre);
            f.basculerPleinEcran();
            QTRY_VERIFY(f.isFullScreen() && !ouvrir() && !barre->isVisible() && !gauche->isVisible());
            f.montrerArborescence(!arbre);
            QVERIFY(!ouvrir() && !gauche->isVisible());
            f.basculerPleinEcran();
            if (arbre)
                QTRY_VERIFY(aCote());
            else
                QTRY_VERIFY(enHaut());
        }
        // Le filtre s'atteint même en plein écran.
        f.basculerPleinEcran();
        QTest::keyClick(&f, Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(gauche->isVisible());
        f.basculerPleinEcran();
        QTRY_VERIFY(enHaut());
    }

    void ongletsTouteLaLargeur()
    {
        Fenetre f;
        f.resize(1200, 800);
        f.montrerArborescence(false);
        f.show();
        auto *barre = f.findChild<QTabWidget *>("gauche")->tabBar();
        for (int n = 1; n <= 20; ++n) {
            copier(QString("Onglets/Un titre assez long pour être coupé %1.pdf").arg(n));
            f.ouvrir(d(QString("Onglets/Un titre assez long pour être coupé %1.pdf").arg(n)));
            QCOMPARE(barre->count(), n);
            QTRY_VERIFY(barre->tabRect(n - 1).width() > 0);
            int min = 9999, max = 0;
            for (int i = 0; i < n; ++i) {
                min = std::min(min, barre->tabRect(i).width());
                max = std::max(max, barre->tabRect(i).width());
            }
            QVERIFY2(max - min <= 1, qPrintable(QString("%1 onglets : %2 à %3").arg(n).arg(min).arg(max)));
            QVERIFY(min >= 130);
            if (n * 130 < barre->width())
                QVERIFY(std::abs(barre->tabRect(n - 1).right() + 1 - barre->tabRect(0).left() - barre->width()) <= 1);
        }
    }

    void avancementDansLArborescence()
    {
        copier("Lu/Radar.pdf");
        QFile::remove(Reglages::dossier() + "/lecture.json");
        Fiches::instance().relirePositions();
        const Coffre c = coffre({d("Lu")});
        int moitie = 0;
        {
            Fenetre f;
            montrer(f, c);
            QTest::qWait(300);
            QCOMPARE(avancement(f, "Radar"), 0); // jamais ouvert : pas de barre
            auto *o = f.ouvrir(d("Lu/Radar.pdf"));
            QTRY_VERIFY(o->estCharge());
            const int pages = o->vue()->infos().nbPages();
            QTRY_VERIFY(avancement(f, "Radar") > 0);
            const int debut = avancement(f, "Radar");
            o->allerA({pages - 1, 0});
            QTRY_VERIFY(avancement(f, "Radar") > debut * (pages - 1)); // suit la lecture
            const int fin = avancement(f, "Radar");
            o->allerA({pages / 2, 0});
            QTRY_COMPARE(Fiches::instance().de(d("Lu/Radar.pdf")).page, pages / 2);
            QTRY_VERIFY(avancement(f, "Radar") < fin);
            moitie = avancement(f, "Radar");
            QCOMPARE(Fiches::instance().de(d("Lu/Radar.pdf")).pages, pages);
        }
        // Après fermeture, d'après ce qui est enregistré.
        Fiches::instance().relirePositions();
        Fenetre f;
        montrer(f, c);
        QTRY_COMPARE(avancement(f, "Radar"), moitie);
        PositionLecture p;
        QVERIFY(Lecture::lire(d("Lu/Radar.pdf"), p));
        QVERIFY(p.pages > 1);
    }

    void couverturesHorsDesDossiers()
    {
        const QByteArray avant = empreinte(d("Radar"));
        const QString ici = Reglages::dossier() + "/couvertures";
        QDir(ici).removeRecursively();
        Fenetre f;
        montrer(f, coffre({d("Radar")}));
        for (const char *n : {"Speckle", "Annexe"}) {
            const QString chemin = d(QString("Radar/%1.pdf").arg(n));
            QTRY_VERIFY(!Fiches::instance().de(chemin).couverture.isNull());
            QCOMPARE(Fiches::instance().de(chemin).couverture.height(), Fiches::HAUTEUR);
            QVERIFY(QFile::exists(Vignettes::fichier(chemin, Vignettes::Petite)));
            QVERIFY(Vignettes::fichier(chemin, Vignettes::Petite).startsWith(ici + '/'));
            QVERIFY(!Fiches::instance().de(chemin).entamee());
        }
        QCOMPARE(QDir(ici).entryList(QDir::Files).size(), 2); // rien pour le markdown
        QCOMPARE(empreinte(d("Radar")), avant);
    }

    void couvertureSuitLeFichier()
    {
        copier("Change/Livre.pdf", "annexe été à 2.pdf");
        Fenetre f;
        montrer(f, coffre({d("Change")}));
        const QString chemin = d("Change/Livre.pdf");
        QTRY_VERIFY(!Fiches::instance().de(chemin).couverture.isNull());
        const int pages = Fiches::instance().de(chemin).pages;
        const QImage avant = Fiches::instance().de(chemin).couverture;
        copier("Change/Livre.pdf");
        QTRY_VERIFY(Fiches::instance().de(chemin).pages != pages);
        QVERIFY(Fiches::instance().de(chemin).couverture != avant);
        // Illisible un moment : la couverture précédente reste.
        const QImage apres = Fiches::instance().de(chemin).couverture;
        QFile x(chemin);
        QVERIFY(x.open(QIODevice::WriteOnly) && x.write("pas un PDF") > 0);
        x.close();
        QTest::qWait(700);
        QCOMPARE(Fiches::instance().de(chemin).couverture, apres);
    }

    void ancienneSeance()
    {
        const auto partage = [](const Fenetre &f) { return qobject_cast<QSplitter *>(f.arborescence()->parentWidget()->parentWidget()); };
        auto *f = new Fenetre;
        montrer(*f, coffre({d({})}));
        QVERIFY(partage(*f));
        QCOMPARE(partage(*f)->handleWidth(), 1);
        QCOMPARE(partage(*f)->widget(0)->width(), 309);
        QVERIFY(partage(*f)->widget(0)->minimumWidth() >= 230); // ses icônes tiennent toujours
        f->close();
        delete f;
        // Enregistrée par une version précédente, avec une séparation plus large.
        QSplitter ancien;
        ancien.addWidget(new QWidget);
        ancien.addWidget(new QWidget);
        ancien.setHandleWidth(5);
        ancien.resize(1200, 800);
        ancien.setSizes({400, 795});
        Seance::instance().enregistrer();
        bool la = false;
        Reglages::modifier("session.json", [&](QJsonObject &o) {
            QJsonArray l = o["fenetres"].toArray();
            QJsonObject x = l.at(0).toObject();
            la = l.size() == 1 && x.contains("partage");
            x["partage"] = QString::fromLatin1(ancien.saveState().toBase64());
            l[0] = x;
            o["fenetres"] = l;
        });
        QVERIFY(la);
        Seance::instance().demarrer();
        Fenetre g;
        g.resize(1200, 800);
        g.show();
        g.reprendre();
        QTRY_VERIFY(g.arborescence()->isVisible());
        QCOMPARE(partage(g)->handleWidth(), 1);
        QVERIFY(std::abs(partage(g)->widget(0)->width() - 400) < 10); // la largeur choisie reste
    }

    void clicsSurLaLigne()
    {
        Fenetre f;
        montrer(f, coffre({d({})}));
        auto *a = f.arborescence()->arbre();
        QTRY_VERIFY(element(f, "Radar"));
        const auto cliquer = [&](const QString &nom, int x) { QTest::mouseClick(a->viewport(), Qt::LeftButton, {}, {x, a->visualItemRect(element(f, nom)).center().y()}); };
        auto *dossier = element(f, "Radar");
        QVERIFY(!dossier->isExpanded());
        cliquer("Radar", 8 + 6 + 16 + 7); // sur le chevron
        QVERIFY(dossier->isExpanded());
        QTRY_VERIFY(element(f, "Speckle"));
        cliquer("Radar", 8 + 6 + 16 + 7);
        QVERIFY(!dossier->isExpanded());
        cliquer("Radar", 150); // sur le nom
        QVERIFY(dossier->isExpanded());
        QCOMPARE(f.nbOnglets(), 0);
        QTRY_VERIFY(a->visualItemRect(element(f, "Speckle")).height() >= 40);
        cliquer("Speckle", 12); // tout à gauche, sur les repères
        QCOMPARE(f.nbOnglets(), 1);
        cliquer("Annexe", 60); // sur la couverture
        QCOMPARE(f.nbOnglets(), 2);
        cliquer("Speckle", a->viewport()->width() - 12); // sur « PDF »
        QCOMPARE(f.courant()->chemin(), d("Radar/Speckle.pdf"));
        QCOMPARE(f.nbOnglets(), 2);
        // Un double clic sur le chevron compte pour deux clics.
        cliquer("Radar", 8 + 6 + 16 + 7);
        QVERIFY(!dossier->isExpanded());
        QTest::mouseDClick(a->viewport(), Qt::LeftButton, {}, {8 + 6 + 16 + 7, a->visualItemRect(dossier).center().y()});
        QVERIFY(dossier->isExpanded());
    }

    void lesDeuxThemes()
    {
        Fenetre f;
        montrer(f, coffre({d({})}));
        QTRY_VERIFY(f.ouvrir(d("Optique.pdf"))->estCharge());
        for (const auto choix : {Theme::Sombre, Theme::Claire, Theme::Sombre}) {
            Theme::instance().definirInterface(choix);
            const Couleurs &c = Theme::couleurs();
            QTest::qWait(50);
            const QImage i = f.grab().toImage();
            const auto a = [&](const QWidget *w, QPoint p) { return i.pixelColor(w->mapTo(&f, p)); };
            const auto *arbre = f.arborescence()->arbre()->viewport();
            QCOMPARE(a(arbre, {arbre->width() - 3, arbre->height() - 3}), c.cote);
            QCOMPARE(i.pixelColor(250, 2), c.barre);
            auto *v = f.courant()->vue();
            QCOMPARE(a(v->viewport(), {3, 30}), c.vue); // à côté de la page
            QCOMPARE(a(v->verticalScrollBar(), {0, v->verticalScrollBar()->height() - 2}), c.vue); // et derrière la barre
            QCOMPARE(a(f.courant()->findChild<QLabel *>("fil"), {-2, 2}), c.fond);
        }
        Theme::instance().definirInterface(Theme::Claire);
    }

    void grandDossier()
    {
        QVERIFY(QDir().mkpath(d("Grand")));
        for (int i = 0; i < 5000; ++i)
            QVERIFY(QFile::link(d("Optique.pdf"), d(QString("Grand/Livre %1.pdf").arg(i))));
        QDir(Reglages::dossier() + "/couvertures").removeRecursively();
        Fenetre f;
        f.resize(1200, 800);
        f.show();
        QElapsedTimer t;
        t.start();
        f.definirCoffre(coffre({d("Grand")}));
        auto *a = f.arborescence()->arbre();
        QTRY_COMPARE(a->topLevelItem(0)->childCount(), 5000);
        a->viewport()->grab();
        const auto ouverture = t.restart();
        constexpr int PAS = 200;
        auto *b = a->verticalScrollBar();
        for (int i = 0; i <= PAS; ++i) {
            b->setValue(qRound(double(b->maximum()) * i / PAS));
            a->viewport()->repaint();
            QCoreApplication::processEvents();
        }
        const auto defilement = t.elapsed();
        qInfo("ouverture %lld ms, %d affichages %lld ms", static_cast<long long>(ouverture), PAS, static_cast<long long>(defilement));
        QVERIFY(ouverture < 3000);
        QVERIFY(defilement < PAS * 40);
        // Seulement ceux qui ont été affichés, et la fin de la liste d'abord.
        QTRY_VERIFY(!Fiches::instance().de(d("Grand/Livre 4999.pdf")).couverture.isNull());
        QTest::qWait(500);
        QVERIFY(QDir(Reglages::dossier() + "/couvertures").entryList(QDir::Files).size() < 4000);
    }
};

QTEST_MAIN(TestGraphisme)
#include "test_graphisme.moc"
