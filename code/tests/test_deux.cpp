#include "coffre/Coffre.h"
#include "interface/Arborescence.h"
#include "interface/Fenetre.h"
#include "interface/Fiches.h"
#include "interface/Milieu.h"
#include "interface/PanneauPdf.h"
#include "interface/Seance.h"
#include "interface/Theme.h"
#include "reglages/Fichier.h"
#include "reglages/Session.h"
#include <QJsonArray>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QScrollBar>
#include <QSplitter>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTreeWidget>
#include <QtTest>

class FenetreTest : public Fenetre
{
public:
    QStringList messages, aOuvrir;
    void deposer(const QString &chemin, QPoint ou)
    {
        QMimeData m;
        m.setUrls({QUrl::fromLocalFile(chemin)});
        QDropEvent e(ou, Qt::CopyAction, &m, Qt::LeftButton, {});
        dropEvent(&e);
    }

protected:
    void prevenir(const QString &t) override { messages << t; }
    void ouvrirDehors(const QString &, bool) override {}
    bool confirmer(const QString &, const QString &) override { return true; }
    QStringList demanderFichiers(const QString &) override { return aOuvrir; }
};

// Fenêtre coupée en deux côtés, chacun avec ses onglets, pour lire ensemble des
// fichiers différents. Les clics passent par la fenêtre, comme les vrais.
class TestDeux : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
public:
    ~TestDeux() override { delete &Fiches::instance(); } // avant d'effacer m_dir, où il écrit

private:
    QStringList m_avant;
    QStringList fichiers() const
    {
        QStringList r;
        for (const QFileInfo &f : QDir(d({})).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name))
            r << QString("%1 %2 %3").arg(f.fileName()).arg(f.size()).arg(f.lastModified().toMSecsSinceEpoch());
        return r;
    }
    QString d(const QString &nom) const { return m_dir.path() + "/livres" + (nom.isEmpty() ? "" : "/" + nom); }
    void copier(const QString &nom, const char *source = "principal.pdf") const
    {
        QVERIFY(QDir().mkpath(QFileInfo(d(nom)).path()));
        QFile::remove(d(nom));
        QVERIFY(QFile::copy(QString(DONNEES "/") + source, d(nom)));
    }
    void ouvrirCoffre(Fenetre &f, int largeur = 1600) const
    {
        Coffre c;
        c.id = "livres";
        c.nom = "Livres";
        c.dossiers = {d({})};
        Coffres::enregistrer(c);
        f.resize(largeur, 900);
        f.show();
        f.definirCoffre(c);
        f.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&f));
        QTRY_VERIFY(element(f, "B"));
    }
    static QTreeWidgetItem *element(const Fenetre &f, const QString &nom)
    {
        for (QTreeWidgetItemIterator i(f.arborescence()->arbre()); *i; ++i)
            if ((*i)->text(0) == nom)
                return *i;
        return nullptr;
    }
    static void clic(Fenetre &f, const QWidget *w, QPoint p, Qt::MouseButton b = Qt::LeftButton)
    {
        QTest::mouseClick(f.windowHandle(), b, {}, w->mapTo(&f, p));
    }
    static void clic(Fenetre &f, const QWidget *w) { clic(f, w, w->rect().center()); }
    static void choisir(Fenetre &f, const QString &nom) // dans les dossiers
    {
        auto *a = f.arborescence()->arbre();
        a->scrollToItem(element(f, nom));
        clic(f, a->viewport(), a->visualItemRect(element(f, nom)).center());
    }
    static QTabWidget *barre(const Fenetre &f, int cote) { return f.findChild<QTabWidget *>(cote ? "droite" : "gauche"); }
    static QStringList noms(const Fenetre &f, int cote)
    {
        QStringList r;
        for (int i = 0; i < barre(f, cote)->count(); ++i)
            r << barre(f, cote)->tabText(i);
        return r;
    }
    static QStringList fichiers(const Fenetre &f, int cote) // comme noms(), sans l'endroit affiché
    {
        QStringList r;
        for (int i = 0; i < barre(f, cote)->count(); ++i)
            r << QFileInfo(static_cast<Onglet *>(barre(f, cote)->widget(i))->chemin()).completeBaseName();
        return r;
    }
    // Tire un onglet à la souris jusqu'à cet endroit de la fenêtre.
    static void tirer(Fenetre &f, int cote, int i, QPoint ou)
    {
        QCoreApplication::processEvents(); // la fenêtre se dispose : sinon la souris viserait à côté
        auto *b = barre(f, cote)->tabBar();
        const auto centre = [&] { return b->mapTo(&f, b->tabRect(i).center()); };
        QTRY_COMPARE(f.childAt(centre()), b); // une croix y passe tant que la barre s'anime
        const QPoint de = centre();
        QTest::mousePress(f.windowHandle(), Qt::LeftButton, {}, de);
        for (int k = 1; k <= 6; ++k)
            QTest::mouseMove(f.windowHandle(), de + (ou - de) * k / 6);
    }
    static void lacher(Fenetre &f, QPoint ou) { QTest::mouseRelease(f.windowHandle(), Qt::LeftButton, {}, ou); }
    static void glisser(Fenetre &f, int cote, int i, QPoint ou)
    {
        tirer(f, cote, i, ou);
        lacher(f, ou);
    }
    static QPoint surLaBarre(const Fenetre &f, int cote, int rang) // juste avant l'onglet de ce rang
    {
        QCoreApplication::processEvents();
        auto *b = barre(f, cote)->tabBar();
        const QRect r = b->tabRect(std::min(rang, b->count() - 1));
        return b->mapTo(&f, QPoint(rang < b->count() ? r.left() + 8 : r.right() - 8, 20));
    }
    static bool visible(const Fenetre &f, int cote, int i) // et non caché derrière les flèches
    {
        auto *b = barre(f, cote)->tabBar();
        const bool fleches = b->tabRect(0).left() < 0 || b->tabRect(b->count() - 1).right() >= b->width();
        return b->rect().adjusted(0, 0, fleches ? -60 : 0, 0).contains(b->tabRect(i))
               && f.childAt(b->mapTo(&f, b->tabRect(i).center())) == b; // une croix y passe quand la barre s'anime encore
    }
    static bool croixEnPlace(const Fenetre &f)
    {
        for (int c : {0, 1})
            for (int i = 0; i < barre(f, c)->count(); ++i)
                if (auto *b = barre(f, c)->tabBar(); b->isVisible() && std::abs(b->tabButton(i, QTabBar::RightSide)->geometry().right() - b->tabRect(i).right()) > 14)
                    return false;
        return true;
    }
    static QPoint surLesPages(const Fenetre &f, int cote) { return barre(f, cote)->mapTo(&f, QPoint(barre(f, cote)->width() / 2, 400)); }
    static int reperes(const Fenetre &f) // et l'onglet sous la souris
    {
        int n = 0;
        for (auto *w : f.findChildren<QWidget *>())
            n += w->isVisible() && w->testAttribute(Qt::WA_TransparentForMouseEvents) && (w->parentWidget() == &f || w->parentWidget() == barre(f, 0) || w->parentWidget() == barre(f, 1));
        return n;
    }
    static OngletPdf *pdf(const Fenetre &f, int cote) { return qobject_cast<OngletPdf *>(f.montre(cote)); }
    static QToolButton *icone(const Fenetre &f)
    {
        for (auto *b : f.findChildren<QToolButton *>())
            if (b->toolTip().startsWith("Fenêtre scindée"))
                return b;
        return nullptr;
    }
    static bool luDesDeuxCotes(const Fenetre &f)
    {
        for (int c : {0, 1})
            if (auto *o = pdf(f, c); o && !o->estCharge())
                return false;
        return true;
    }
    // Clic droit, puis cette entrée du menu ; rend faux si elle est grisée ou absente.
    static bool menu(Fenetre &f, const QWidget *w, QPoint p, const QString &texte)
    {
        clic(f, w, p, Qt::RightButton);
        auto *m = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if (!m)
            return false;
        QAction *a = nullptr;
        for (auto *x : m->actions())
            if (x->text().startsWith(texte))
                a = x;
        const bool oui = a && a->isEnabled();
        m->close();
        if (oui)
            a->trigger();
        return oui;
    }
    static bool aCote(Fenetre &f, const QString &nom)
    {
        auto *a = f.arborescence()->arbre();
        return menu(f, a->viewport(), a->visualItemRect(element(f, nom)).center(), "Ouvrir à côté");
    }
    static bool ongletACote(Fenetre &f, int cote, int i)
    {
        auto *b = barre(f, cote)->tabBar();
        return menu(f, b, b->tabRect(i).center(), "Ouvrir à côté");
    }
    static bool orange(const QWidget *w, QPoint p) { return const_cast<QWidget *>(w)->grab().toImage().pixelColor(p) == Theme::couleurs().accent; }
    static bool ongletOrange(const Fenetre &f, int cote)
    {
        auto *b = barre(f, cote)->tabBar();
        return orange(b, {b->tabRect(b->currentIndex()).center().x(), 7});
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", (m_dir.path() + "/config").toUtf8());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nulle/part");
        for (const char *n : {"A.pdf", "B.pdf", "C.pdf", "D.pdf"})
            copier(n);
        copier("annexe été à 2.pdf", "annexe été à 2.pdf");
        QFile f(d("Catalogue.md"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("# Catalogue\n\n[A](A.pdf) [B page 3](B.pdf#page=3) [soi](Catalogue.md#Suite) [autre](Autre.md)\n\n## Suite\n\nTexte.\n");
        f.close();
        QFile g(d("Autre.md"));
        QVERIFY(g.open(QIODevice::WriteOnly));
        g.write("# Autre\n");
        g.close();
        Theme::instance().demarrer(); // avec le style de l'application
        m_avant = fichiers();
        QCOMPARE(m_avant.size(), 7);
    }
    void cleanupTestCase() { QCOMPARE(fichiers(), m_avant); } // rien n'est écrit dans les dossiers du coffre

    // Comparer avec un PDF déjà scindé.
    void iconePuisFichier()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        QVERIFY(!icone(f)->isEnabled()); // rien à comparer
        choisir(f, "C");
        choisir(f, "A");
        auto *a = pdf(f, 0);
        QTRY_VERIFY(a->estCharge());
        QVERIFY(icone(f)->isEnabled() && !icone(f)->isChecked());
        a->basculerSommaire();
        a->basculerDouble();
        QTRY_VERIFY(a->estCharge());
        a->moitie(0)->allerA({1, 0.2});
        a->moitie(1)->allerA({3, 0.1});

        clic(f, icone(f));
        QVERIFY(f.enDeux() && icone(f)->isChecked());
        QVERIFY(barre(f, 1)->isVisible() && !f.montre(1));
        QCOMPARE(f.affiche(), a); // le côté vide ne prend pas les commandes
        QCOMPARE(noms(f, 0), (QStringList{"C", "A"}));
        clic(f, barre(f, 1));
        QCOMPARE(f.coteActif(), 0);

        choisir(f, "B");
        auto *b = pdf(f, 1);
        QVERIFY(b && b != a);
        QCOMPARE(noms(f, 0), (QStringList{"C", "A"}));
        QCOMPARE(noms(f, 1), QStringList{"B"});
        QCOMPARE(f.affiche(), b);
        QCOMPARE(f.nbOnglets(), 3);
        QTRY_VERIFY(b->estCharge());
        QVERIFY(!b->sommaireMontre() && b->aSommaire()); // la place manque ; F9 le montre
        QVERIFY(a->doubleVue() && !b->doubleVue());
        QCOMPARE(a->moitie(0)->position(), (PdfVue::Position{1, 0.2}));
        QCOMPARE(a->moitie(1)->position(), (PdfVue::Position{3, 0.1}));
        // Trois colonnes de même largeur, dont les outils sont alignés.
        const int l = b->vue()->width();
        QVERIFY(l > 380);
        for (int i : {0, 1}) {
            QVERIFY2(std::abs(a->moitie(i)->width() - l) <= 4, qPrintable(QString("%1 et %2").arg(a->moitie(i)->width()).arg(l)));
            QCOMPARE(a->moitie(i)->mapTo(&f, QPoint()).y(), b->vue()->mapTo(&f, QPoint()).y());
            QTRY_VERIFY(a->moitie(i)->pageRendue(a->moitie(i)->pageCourante()));
        }
        QTRY_VERIFY(b->vue()->pageRendue(0));

        // Tout revient dans une seule barre, sans rien fermer ni déplacer.
        clic(f, icone(f));
        QVERIFY(!f.enDeux() && !icone(f)->isChecked() && !barre(f, 1)->isVisible());
        QCOMPARE(noms(f, 0), (QStringList{"C", "A", "B"}));
        QCOMPARE(f.affiche(), b);
        QVERIFY(b->isVisible() && b->vue()->hasFocus());
        f.ouvrir(d("A.pdf"));
        QVERIFY(a->doubleVue());
        QCOMPARE(a->moitie(0)->position().page, 1);
        QCOMPARE(a->moitie(1)->position().page, 3);
        QTRY_COMPARE(barre(f, 0)->width(), f.width() - barre(f, 0)->mapTo(&f, QPoint()).x());
    }

    void coteActif()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        choisir(f, "A");
        QVERIFY(aCote(f, "B"));
        QVERIFY(f.enDeux());
        QTRY_VERIFY(luDesDeuxCotes(f));
        auto *a = pdf(f, 0), *b = pdf(f, 1);
        QCOMPARE(f.coteActif(), 1);
        QVERIFY(b->vue()->hasFocus());
        QVERIFY(!ongletOrange(f, 0) && ongletOrange(f, 1));
        const auto touche = [&](Qt::Key k, Qt::KeyboardModifiers m = {}) { QTest::keyClick(f.windowHandle(), k, m); };
        touche(Qt::Key_N);
        QCOMPARE(b->vue()->pageCourante(), 1);
        QCOMPARE(a->vue()->pageCourante(), 0);
        // Un clic dans l'autre page.
        clic(f, a->vue()->viewport(), {30, 300});
        QCOMPARE(f.coteActif(), 0);
        QCOMPARE(f.affiche(), a);
        QVERIFY(a->vue()->hasFocus());
        QVERIFY(ongletOrange(f, 0) && !ongletOrange(f, 1));
        QVERIFY(f.windowTitle().startsWith("A "));
        QCOMPARE(f.arborescence()->arbre()->currentItem(), element(f, "A"));
        touche(Qt::Key_N);
        touche(Qt::Key_N);
        QCOMPARE(a->vue()->pageCourante(), 2);
        QCOMPARE(b->vue()->pageCourante(), 1);
        touche(Qt::Key_End);
        QCOMPARE(b->vue()->pageCourante(), 1);
        // La molette fait défiler l'autre côté sans l'activer.
        const int y = b->vue()->verticalScrollBar()->value();
        const QPoint p = b->vue()->viewport()->mapTo(&f, QPoint(50, 200));
        QWheelEvent e(p, f.mapToGlobal(p), {}, {0, -120}, {}, {}, Qt::NoScrollPhase, false);
        QApplication::sendEvent(f.windowHandle(), &e);
        QVERIFY(b->vue()->verticalScrollBar()->value() > y);
        QCOMPARE(f.coteActif(), 0);
        // Un bouton de l'autre côté agit, et l'active.
        const double z = b->vue()->zoom();
        for (auto *x : b->findChildren<QToolButton *>())
            if (x->toolTip().startsWith("Agrandir"))
                clic(f, x);
        QVERIFY(b->vue()->zoom() > z);
        QCOMPARE(f.coteActif(), 1);
        QVERIFY(b->vue()->hasFocus());
        // Un onglet aussi.
        clic(f, barre(f, 0)->tabBar(), barre(f, 0)->tabBar()->tabRect(0).center());
        QCOMPARE(f.coteActif(), 0);
        // Document scindé du côté actif : un seul trait orange parmi les moitiés.
        touche(Qt::Key_V);
        QVERIFY(a->doubleVue() && !b->doubleVue());
        const auto traits = [&] {
            int n = 0;
            for (auto *x : f.findChildren<PanneauPdf *>())
                n += x->isVisible() && orange(x, {50, 1});
            return n;
        };
        QCOMPARE(traits(), 1);
        clic(f, b->vue()->viewport(), {30, 300});
        QCOMPARE(traits(), 0); // seul son onglet le porte
        QVERIFY(ongletOrange(f, 1));
        clic(f, a->moitie(0)->viewport(), {30, 300});
        QCOMPARE(traits(), 1);
        QCOMPARE(a->moitieActive(), 0);
        QVERIFY(a->moitie(0)->hasFocus());
        // La touche Tab mène à l'autre côté, qui devient actif.
        for (int i = 0; i < 40 && f.coteActif() == 0; ++i) {
            touche(Qt::Key_Tab);
            QTest::qWait(1);
        }
        QCOMPARE(f.coteActif(), 1);
        QVERIFY(b->isAncestorOf(QApplication::focusWidget()));
    }

    void dejaOuvert()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        for (const char *n : {"A", "B", "C"})
            choisir(f, n);
        auto *b = f.ouvrir(d("B.pdf"));
        QTRY_VERIFY(b->estCharge());
        b->allerA({2, 0.3});
        b->vue()->definirZoom(0.8);
        const auto la = b->position();
        choisir(f, "C");
        clic(f, icone(f));
        choisir(f, "B"); // s'ouvre aussi à droite, au même endroit
        auto *b2 = pdf(f, 1);
        QVERIFY(b2 && b2 != b);
        QCOMPARE(fichiers(f, 0), (QStringList{"A", "B", "C"}));
        QCOMPARE(fichiers(f, 1), QStringList{"B"});
        QTRY_VERIFY(luDesDeuxCotes(f));
        for (auto *o : {b, b2}) {
            QCOMPARE(o->position().page, 2);
            QVERIFY(std::abs(o->position().decalage - la.decalage) < 0.01);
            QCOMPARE(o->vue()->zoom(), 0.8);
        }
        QVERIFY(b2->vue()->hasFocus());
        // Un clic dans les dossiers sert le côté actif ; ce qui y est ouvert n'est pas rouvert.
        choisir(f, "A");
        QCOMPARE(f.coteActif(), 1);
        QCOMPARE(fichiers(f, 1), (QStringList{"B", "A"}));
        choisir(f, "B");
        QCOMPARE(f.affiche(), b2);
        clic(f, barre(f, 0)->tabBar(), barre(f, 0)->tabBar()->tabRect(0).center());
        choisir(f, "B");
        QCOMPARE(f.affiche(), b);
        choisir(f, "D");
        QCOMPARE(fichiers(f, 0), (QStringList{"A", "B", "C", "D"}));
        QCOMPARE(fichiers(f, 1), (QStringList{"B", "A"}));
        // Demandé de l'extérieur : l'onglet déjà ouvert, où qu'il soit.
        clic(f, barre(f, 1)->tabBar(), barre(f, 1)->tabBar()->tabRect(0).center());
        f.retrouver(d("C.pdf"));
        QCOMPARE(f.coteActif(), 0);
        QCOMPARE(f.affiche()->chemin(), d("C.pdf"));
        QCOMPARE(f.nbOnglets(), 6);
        // Comparer un PDF à lui-même.
        clic(f, icone(f));
        while (f.nbOnglets() > 1)
            QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        const QString seul = fichiers(f, 0).first();
        QVERIFY(ongletACote(f, 0, 0));
        QCOMPARE(fichiers(f, 0), QStringList{seul});
        QCOMPARE(fichiers(f, 1), QStringList{seul});
        f.aOuvrir = {d("annexe été à 2.pdf")};
        QTest::keyClick(&f, Qt::Key_O, Qt::ControlModifier);
        QCOMPARE(fichiers(f, 1), (QStringList{seul, "annexe été à 2"}));
    }

    void clicDroit()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        QVERIFY(!aCote(f, "A")); // à côté de rien
        choisir(f, "A");
        QTRY_VERIFY(luDesDeuxCotes(f));
        QVERIFY(!menu(f, f.arborescence()->arbre()->viewport(), f.arborescence()->arbre()->visualItemRect(f.arborescence()->arbre()->topLevelItem(0)).center(),
                      "Ouvrir à côté")); // un dossier
        QVERIFY(aCote(f, "B"));
        QCOMPARE(noms(f, 1), QStringList{"B"});
        QVERIFY(std::abs(barre(f, 0)->width() - 289 - barre(f, 1)->width()) < 12); // pages de même largeur, sommaire en plus
        QVERIFY(aCote(f, "C")); // à côté de B, que l'on lit
        QCOMPARE(noms(f, 0), (QStringList{"A", "C"}));
        QCOMPARE(f.coteActif(), 0);
        QCOMPARE(pdf(f, 0)->chemin(), d("C.pdf"));
        // Un onglet s'ouvre aussi de l'autre côté, là où lui en est, et reste en place.
        auto *a = static_cast<OngletPdf *>(barre(f, 0)->widget(0));
        a->allerA({3, 0});
        QVERIFY(ongletACote(f, 0, 0));
        QCOMPARE(fichiers(f, 0), (QStringList{"A", "C"}));
        QCOMPARE(fichiers(f, 1), (QStringList{"B", "A"}));
        QVERIFY(f.affiche()->chemin() == d("A.pdf") && f.affiche() != a);
        QTRY_VERIFY(luDesDeuxCotes(f));
        QCOMPARE(f.courant()->position().page, 3);
        QVERIFY(ongletACote(f, 0, 0)); // il y est déjà : montré, sans en ouvrir un troisième
        QCOMPARE(f.nbOnglets(), 4);
        QCOMPARE(f.coteActif(), 1);
        // Ou coupe la fenêtre.
        QTest::keyClick(f.windowHandle(), Qt::Key_V, Qt::ShiftModifier);
        QVERIFY(!f.enDeux());
        QCOMPARE(fichiers(f, 0), (QStringList{"A", "C", "B", "A"}));
        QVERIFY(ongletACote(f, 0, 2));
        QCOMPARE(fichiers(f, 0), (QStringList{"A", "C", "B", "A"}));
        QCOMPARE(noms(f, 1).size(), 1);
        QCOMPARE(f.montre(1)->chemin(), d("B.pdf"));
        QTRY_VERIFY(luDesDeuxCotes(f));
        // Parmi deux onglets du même fichier, celui sur lequel on a cliqué.
        QTest::keyClick(f.windowHandle(), Qt::Key_V, Qt::ShiftModifier);
        static_cast<OngletPdf *>(barre(f, 0)->widget(3))->allerA({1, 0});
        QVERIFY(ongletACote(f, 0, 0));
        QTRY_VERIFY(luDesDeuxCotes(f));
        QCOMPARE(pdf(f, 1)->position().page, 3);
        QVERIFY(!pdf(f, 1)->sommaireMontre());
    }

    void fermerUnCote()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        choisir(f, "A");
        QVERIFY(aCote(f, "B"));
        choisir(f, "C");
        QCOMPARE(noms(f, 1), (QStringList{"B", "C"}));
        const auto fermer = [&] { QTest::keyClick(f.windowHandle(), Qt::Key_W, Qt::ControlModifier); };
        fermer();
        QVERIFY(f.enDeux());
        QCOMPARE(f.affiche()->chemin(), d("B.pdf"));
        fermer(); // le dernier de droite
        QVERIFY(!f.enDeux() && !barre(f, 1)->isVisible() && !icone(f)->isChecked());
        QCOMPARE(f.affiche()->chemin(), d("A.pdf"));
        QVERIFY(f.affiche()->isAncestorOf(QApplication::focusWidget()));
        QVERIFY(ongletOrange(f, 0));
        // Le dernier de gauche : ceux de droite prennent toute la place.
        QVERIFY(aCote(f, "B"));
        choisir(f, "C");
        QTRY_VERIFY(luDesDeuxCotes(f));
        pdf(f, 1)->allerA({2, 0});
        clic(f, pdf(f, 0)->vue()->viewport(), {30, 300});
        fermer();
        QVERIFY(!f.enDeux());
        QCOMPARE(noms(f, 0), (QStringList{"B", "C"}));
        QCOMPARE(f.affiche()->chemin(), d("C.pdf"));
        QCOMPARE(f.courant()->position().page, 2);
        // La croix d'un onglet de l'autre côté.
        QVERIFY(aCote(f, "A"));
        QTRY_VERIFY(luDesDeuxCotes(f));
        auto *b = barre(f, 0)->tabBar();
        clic(f, b->tabButton(1, QTabBar::RightSide));
        QCOMPARE(noms(f, 0), QStringList{"B"});
        QCOMPARE(noms(f, 1), QStringList{"A"});
        QCOMPARE(f.coteActif(), 0);
        QTRY_VERIFY(luDesDeuxCotes(f)); // B, qu'on découvre
        clic(f, icone(f));
        while (f.nbOnglets() > 0)
            fermer();
        QVERIFY(!icone(f)->isEnabled() && !icone(f)->isChecked());
        choisir(f, "A");
        QCOMPARE(noms(f, 0), QStringList{"A"});
        QVERIFY(icone(f)->isEnabled());
        // Un côté en attente, et plus rien de l'autre.
        FenetreTest g;
        ouvrirCoffre(g);
        choisir(g, "A");
        choisir(g, "B");
        clic(g, icone(g));
        QVERIFY(g.enDeux() && !g.montre(1));
        QTest::keyClick(g.windowHandle(), Qt::Key_W, Qt::ControlModifier);
        QVERIFY(g.enDeux());
        QTest::keyClick(g.windowHandle(), Qt::Key_W, Qt::ControlModifier);
        QVERIFY(!g.enDeux() && !icone(g)->isEnabled());
        QCOMPARE(g.nbOnglets(), 0);
    }

    // Le catalogue reste à gauche, les livres s'ouvrent à droite.
    void liensDeLAutreCote()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        choisir(f, "A");
        choisir(f, "Catalogue");
        auto *cat = qobject_cast<OngletMarkdown *>(f.affiche());
        QTRY_VERIFY(cat && cat->estCharge());
        clic(f, icone(f));
        emit cat->vue()->lienActive("B.pdf#page=3", true);
        QTRY_COMPARE(noms(f, 1), QStringList{"B"});
        QTRY_VERIFY(luDesDeuxCotes(f));
        QTRY_COMPARE(pdf(f, 1)->vue()->pageCourante(), 2);
        QCOMPARE(f.montre(0), cat);
        emit cat->vue()->lienActive("A.pdf", true); // ouvert aussi derrière le catalogue, qu'il ne doit pas cacher
        QTRY_COMPARE(fichiers(f, 1), (QStringList{"B", "A"}));
        QCOMPARE(f.montre(0), cat);
        QCOMPARE(fichiers(f, 0), (QStringList{"A", "Catalogue"}));
        emit cat->vue()->lienActive("Catalogue.md#Suite", true); // lui-même
        QTest::qWait(100);
        QCOMPARE(fichiers(f, 0), (QStringList{"A", "Catalogue"}));
        QCOMPARE(f.nbOnglets(), 4);
        emit cat->vue()->lienActive("B.pdf#page=4", true); // déjà de l'autre côté : le même onglet
        QTRY_COMPARE(pdf(f, 1)->vue()->pageCourante(), 3);
        QCOMPARE(f.nbOnglets(), 4);
        emit cat->vue()->lienActive("Autre.md", true);
        QTRY_COMPARE(fichiers(f, 1), (QStringList{"B", "A", "Autre"}));
        QCOMPARE(f.montre(0), cat);

        // Un lien d'un PDF vers un autre, et vers lui-même.
        clic(f, barre(f, 1)->tabBar(), barre(f, 1)->tabBar()->tabRect(0).center());
        auto *b = f.courant();
        QTRY_VERIFY(b->estCharge());
        PdfLien lien;
        lien.genre = PdfLien::AutrePdf;
        lien.cible = "annexe été à 2.pdf";
        emit b->lienActive(lien);
        QCOMPARE(fichiers(f, 0), (QStringList{"A", "Catalogue", "annexe été à 2"}));
        QCOMPARE(f.montre(1), b);
        lien.cible = "B.pdf";
        lien.dest.page = 3;
        emit b->lienActive(lien);
        QCOMPARE(f.montre(1), b);
        QCOMPARE(b->vue()->pageCourante(), 3);
        QCOMPARE(fichiers(f, 1), (QStringList{"B", "A", "Autre"}));
        // Sans fenêtre scindée, rien ne change.
        clic(f, icone(f));
        emit cat->vue()->lienActive("A.pdf", true);
        QTRY_COMPARE(f.affiche()->chemin(), d("A.pdf"));
        QVERIFY(!f.enDeux());
        QCOMPARE(f.messages, QStringList());
    }

    void fichiersConsultes()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        choisir(f, "A");
        QVERIFY(aCote(f, "B"));
        choisir(f, "C");
        QTRY_VERIFY(luDesDeuxCotes(f));
        clic(f, pdf(f, 0)->vue()->viewport(), {30, 300});
        // Consultés : A, B, C, A.
        QStringList l;
        for (int i = 0; i < 3; ++i) {
            f.pdfPrecedent();
            l << QFileInfo(f.affiche()->chemin()).baseName() + QString::number(f.coteActif());
        }
        QCOMPARE(l, (QStringList{"C1", "B1", "A0"}));
        QVERIFY(f.enDeux());
        f.pdfSuivant();
        QCOMPARE(f.affiche()->chemin(), d("B.pdf"));
        QCOMPARE(f.affiche(), f.montre(1));
        QVERIFY(f.affiche()->isAncestorOf(QApplication::focusWidget()));
        // Ctrl+Tab reste du même côté.
        QTest::keyClick(f.windowHandle(), Qt::Key_Tab, Qt::ControlModifier);
        QCOMPARE(f.affiche()->chemin(), d("C.pdf"));
        QTest::keyClick(f.windowHandle(), Qt::Key_Tab, Qt::ControlModifier);
        QCOMPARE(f.affiche()->chemin(), d("B.pdf"));
        // Glisser un onglet à côté ne laisse pas de trace trompeuse.
        glisser(f, 1, 0, surLesPages(f, 0));
        QCOMPARE(noms(f, 0), (QStringList{"A", "B"}));
        QCOMPARE(f.affiche()->chemin(), d("B.pdf"));
        QCOMPARE(f.coteActif(), 0);
        f.pdfPrecedent();
        QCOMPARE(f.affiche()->chemin(), d("C.pdf"));
    }

    void reprendre_data()
    {
        QTest::addColumn<QString>("disparu");
        QTest::addColumn<bool>("enDeux");
        QTest::newRow("tous là") << QString() << true;
        QTest::newRow("un de droite disparu") << "D.pdf" << true;
        QTest::newRow("tout le côté gauche disparu") << "A.pdf" << false;
    }
    void reprendre()
    {
        QFETCH(QString, disparu);
        QFETCH(bool, enDeux);
        const QByteArray avant = [&] { QFile x(d("A.pdf")); return x.open(QIODevice::ReadOnly) ? x.readAll() : QByteArray(); }();
        Seance::instance().demarrer();
        double part = 0;
        {
            FenetreTest f;
            ouvrirCoffre(f);
            choisir(f, "A");
            QVERIFY(aCote(f, "B"));
            choisir(f, "C");
            choisir(f, "D");
            choisir(f, "C");
            QTRY_VERIFY(luDesDeuxCotes(f));
            auto *a = pdf(f, 0);
            a->basculerDouble();
            QTRY_VERIFY(a->estCharge());
            a->moitie(0)->allerA({1, 0});
            a->moitie(1)->allerA({3, 0});
            pdf(f, 1)->allerA({2, 0});
            auto *s = qobject_cast<QSplitter *>(barre(f, 0)->parentWidget());
            const int w = s->width();
            s->setSizes({w * 7 / 10, w * 3 / 10});
            part = double(s->sizes()[0]) / w;
            clic(f, a->moitie(1)->viewport(), {30, 300});
            f.close();
        }
        if (!disparu.isEmpty())
            QVERIFY(QFile::rename(d(disparu), d(disparu) + ".ailleurs"));
        Seance::instance().demarrer();
        {
            FenetreTest f;
            f.show();
            f.reprendre();
            QTRY_VERIFY(luDesDeuxCotes(f));
            QCOMPARE(f.enDeux(), enDeux);
            if (enDeux) {
                QCOMPARE(noms(f, 0), QStringList{"A"});
                QCOMPARE(noms(f, 1), disparu.isEmpty() ? (QStringList{"B", "C", "D"}) : (QStringList{"B", "C"}));
                auto *a = pdf(f, 0), *c = pdf(f, 1);
                QCOMPARE(c->chemin(), d("C.pdf"));
                QCOMPARE(f.affiche(), a);
                QVERIFY(a->doubleVue() && a->sommaireMontre());
                QCOMPARE(a->moitie(0)->position().page, 1);
                QCOMPARE(a->moitie(1)->position().page, 3);
                QCOMPARE(c->position().page, 2);
                QVERIFY(!c->sommaireMontre());
                QVERIFY(ongletOrange(f, 0) && !ongletOrange(f, 1));
                auto *s = qobject_cast<QSplitter *>(barre(f, 0)->parentWidget());
                QTRY_VERIFY2(std::abs(double(s->sizes()[0]) / s->width() - part) < 0.02, qPrintable(QString::number(double(s->sizes()[0]) / s->width())));
                QVERIFY(QTest::qWaitForWindowActive(&f));
                QTRY_VERIFY(a->isAncestorOf(QApplication::focusWidget()));
            } else {
                QCOMPARE(noms(f, 0), (QStringList{"B", "C", "D"}));
                QVERIFY(f.affiche());
            }
            QCOMPARE(f.messages.size(), disparu.isEmpty() ? 0 : 1);
            f.close();
        }
        if (!disparu.isEmpty())
            QVERIFY(QFile::rename(d(disparu) + ".ailleurs", d(disparu)));
        QFile x(d("A.pdf"));
        QVERIFY(x.open(QIODevice::ReadOnly) && x.readAll() == avant);
        // L'état du coffre seul suffit aussi, et une séance de la version 0.1.0 se lit toujours.
        if (disparu.isEmpty()) {
            Reglages::modifier("session.json", [](QJsonObject &o) {
                auto f = o[u"fenetres"].toArray()[0].toObject();
                f.remove("cotes");
                f.remove("sansSommaire");
                o[u"fenetres"] = QJsonArray{f};
            });
            FenetreTest f;
            f.show();
            QVERIFY(f.ouvrirCoffre(*Coffres::trouver("livres"))->enDeux());
            f.close();
            Seance::instance().demarrer();
        }
    }

    void seanceDeLaVersionPrecedente()
    {
        Reglages::modifier("session.json", [&](QJsonObject &o) {
            o[u"fenetres"] = QJsonArray{QJsonObject{{"coffre", "livres"}, {"onglets", QJsonArray{d("A.pdf"), d("B.pdf"), d("C.pdf")}}, {"actif", 1}}};
        });
        Seance::instance().demarrer();
        FenetreTest f;
        f.show();
        f.reprendre();
        QVERIFY(!f.enDeux());
        QCOMPARE(noms(f, 0), (QStringList{"A", "B", "C"}));
        QCOMPARE(f.affiche()->chemin(), d("B.pdf"));
        QTRY_VERIFY(f.courant()->sommaireMontre());
        f.close();
    }

    void pleinEcran()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        choisir(f, "A");
        QVERIFY(aCote(f, "B"));
        QTRY_VERIFY(luDesDeuxCotes(f));
        auto *a = pdf(f, 0), *b = pdf(f, 1);
        f.basculerPleinEcran();
        QTRY_VERIFY(f.isFullScreen());
        QVERIFY(!barre(f, 0)->tabBar()->isVisible() && !barre(f, 1)->tabBar()->isVisible());
        const auto traits = [&] { // le trait orange, en haut de chaque côté
            const QImage i = f.grab().toImage();
            const auto en = [&](const QWidget *w) { return i.pixelColor(w->mapTo(&f, QPoint(w->width() / 4, 1))) == Theme::couleurs().accent; };
            return QPair(en(barre(f, 0)), en(barre(f, 1)));
        };
        QTRY_COMPARE(traits(), QPair(false, true));
        clic(f, a->vue()->viewport(), {30, 300});
        QCOMPARE(traits(), QPair(true, false));
        QTest::keyClick(f.windowHandle(), Qt::Key_V); // un document scindé a déjà le sien, sur sa moitié active
        QTRY_VERIFY(a->doubleVue() && a->estCharge());
        QCOMPARE(a->moitieActive(), 1);
        QCOMPARE(traits(), QPair(false, false));
        clic(f, b->vue()->viewport(), {30, 300});
        QCOMPARE(traits(), QPair(false, true));
        f.basculerPleinEcran();
        QTRY_VERIFY(barre(f, 0)->tabBar()->isVisible() && barre(f, 1)->tabBar()->isVisible());
        QTRY_COMPARE(traits(), QPair(false, false)); // les onglets le portent
        QTRY_VERIFY(ongletOrange(f, 1));
        f.basculerPleinEcran();
        f.mettreEnDeux(false);
        QTRY_COMPARE(traits(), QPair(false, false));
        QVERIFY(!barre(f, 1)->isVisible());
    }

    void deposerDUnCote()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        choisir(f, "A");
        QVERIFY(aCote(f, "B"));
        f.deposer(d("C.pdf"), barre(f, 0)->mapTo(&f, QPoint(100, 300)));
        QCOMPARE(noms(f, 0), (QStringList{"A", "C"}));
        f.deposer(d("D.pdf"), barre(f, 1)->mapTo(&f, QPoint(100, 300)));
        QCOMPARE(noms(f, 1), (QStringList{"B", "D"}));
    }

    // Glisser un onglet d'un côté à l'autre.
    void glisserUnOnglet()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        for (const char *n : {"A", "B", "C"})
            choisir(f, n);
        // Sans fenêtre scindée : seul l'ordre change.
        glisser(f, 0, 0, surLaBarre(f, 0, 3));
        QCOMPARE(noms(f, 0), (QStringList{"B", "C", "A"}));
        QCOMPARE(reperes(f), 0);
        QTest::qWait(300); // QTabBar anime encore l'onglet

        // Vers un côté qui attend.
        choisir(f, "B");
        auto *b = f.courant();
        QTRY_VERIFY(b->estCharge());
        b->basculerDouble();
        QTRY_VERIFY(b->estCharge());
        b->moitie(0)->allerA({1, 0.2});
        b->moitie(1)->allerA({3, 0.1});
        clic(f, icone(f));
        const QStringList avant = noms(f, 0);
        const int k = int(avant.indexOf("B"));
        tirer(f, 0, k, surLesPages(f, 1));
        QCOMPARE(reperes(f), 2); // la zone, et l'onglet sous la souris
        QCOMPARE(noms(f, 0), avant); // rien n'a bougé tant qu'il n'est pas lâché
        QVERIFY(!f.montre(1));
        lacher(f, surLesPages(f, 1));
        QCOMPARE(reperes(f), 0);
        QCOMPARE(noms(f, 0), (QStringList{avant[!k], avant[k == 2 ? 1 : 2]}));
        QCOMPARE(noms(f, 1), QStringList{"B"});
        QCOMPARE(f.affiche(), b); // le même onglet, tel quel
        QVERIFY(b->doubleVue());
        QCOMPARE(b->moitie(0)->position(), (PdfVue::Position{1, 0.2}));
        QCOMPARE(b->moitie(1)->position(), (PdfVue::Position{3, 0.1}));
        QVERIFY(b->isAncestorOf(QApplication::focusWidget()));
        QCOMPARE(f.coteActif(), 1);
        QVERIFY(ongletOrange(f, 1) && !ongletOrange(f, 0));
        QTRY_VERIFY(luDesDeuxCotes(f)); // celui qu'on découvre à gauche aussi

        // À une place précise, dans les deux sens.
        const QString x = noms(f, 0)[1], y = noms(f, 0)[0];
        glisser(f, 0, 1, surLaBarre(f, 1, 0));
        QCOMPARE(noms(f, 1), (QStringList{x, "B"}));
        choisir(f, "D");
        QCOMPARE(noms(f, 1), (QStringList{x, "B", "D"}));
        glisser(f, 1, 1, surLaBarre(f, 0, 0));
        QCOMPARE(noms(f, 0), (QStringList{"B", y}));
        QCOMPARE(noms(f, 1), (QStringList{x, "D"}));
        glisser(f, 0, 0, surLaBarre(f, 1, 1));
        QCOMPARE(noms(f, 1), (QStringList{x, "B", "D"}));
        QCOMPARE(f.affiche(), b);

        // Renoncer : Échap, ou lâcher ailleurs. L'ordre d'avant est gardé.
        tirer(f, 1, 0, surLesPages(f, 0));
        QCOMPARE(reperes(f), 2);
        QTest::keyClick(f.windowHandle(), Qt::Key_Escape);
        QCOMPARE(reperes(f), 0);
        QTest::mouseMove(f.windowHandle(), surLesPages(f, 0) + QPoint(20, 0));
        QCOMPARE(reperes(f), 0);
        lacher(f, surLesPages(f, 0) + QPoint(20, 0));
        QCOMPARE(noms(f, 1), (QStringList{x, "B", "D"}));
        QCOMPARE(noms(f, 0), QStringList{y});
        QTest::keyClick(f.windowHandle(), Qt::Key_Escape); // ne reste pas confisquée
        // Tiré juste après un clic : pas un double-clic.
        clic(f, barre(f, 1)->tabBar(), barre(f, 1)->tabBar()->tabRect(1).center());
        glisser(f, 1, 1, surLesPages(f, 0));
        QCOMPARE(noms(f, 0), (QStringList{y, "B"}));
        glisser(f, 0, 1, surLaBarre(f, 1, 1));
        QCOMPARE(noms(f, 1), (QStringList{x, "B", "D"}));
        // Un tremblement de la main près de la séparation n'est pas un glissement.
        auto *droite = barre(f, 1)->tabBar();
        QCoreApplication::processEvents();
        const QPoint bord = droite->mapTo(&f, QPoint(2, 20));
        QTRY_COMPARE(f.childAt(bord), droite); // une croix y passe tant que la barre s'anime
        QTest::mousePress(f.windowHandle(), Qt::LeftButton, {}, bord);
        QTest::mouseMove(f.windowHandle(), bord - QPoint(8, 0));
        lacher(f, bord - QPoint(8, 0));
        QCOMPARE(noms(f, 1), (QStringList{x, "B", "D"}));
        // La division annulée au clavier pendant le geste.
        tirer(f, 1, 1, surLesPages(f, 0));
        QTest::keyClick(f.windowHandle(), Qt::Key_V, Qt::ShiftModifier);
        QVERIFY(!f.enDeux());
        QCOMPARE(reperes(f), 0);
        lacher(f, surLesPages(f, 0));
        QCOMPARE(noms(f, 0), (QStringList{y, x, "B", "D"}));
        // Fermé pendant le geste.
        clic(f, icone(f));
        QCOMPARE(noms(f, 1), (QStringList{x, "B", "D"}));
        tirer(f, 1, 1, surLesPages(f, 0));
        QTest::keyClick(f.windowHandle(), Qt::Key_W, Qt::ControlModifier);
        lacher(f, surLesPages(f, 0));
        QCOMPARE(noms(f, 0), QStringList{y});
        QCOMPARE(noms(f, 1), (QStringList{x, "D"}));
        QCOMPARE(reperes(f), 0);

        // Le dernier d'un côté : ce côté disparaît.
        glisser(f, 1, 0, surLesPages(f, 0));
        QCOMPARE(noms(f, 1), QStringList{"D"});
        glisser(f, 1, 0, surLaBarre(f, 0, 1));
        QVERIFY(!f.enDeux() && !barre(f, 1)->isVisible());
        QCOMPARE(noms(f, 0), (QStringList{y, "D", x}));
        QCOMPARE(f.affiche()->chemin(), d("D.pdf"));
        QCOMPARE(f.messages, QStringList());
    }

    // Tirer un onglet sous la barre propose de couper la fenêtre.
    void couperEnGlissant()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        for (const char *n : {"A", "B", "C", "D"})
            choisir(f, n);
        const auto pages = [&](int moitie) { auto *b = barre(f, 0); return b->mapTo(&f, QPoint(b->width() * (moitie ? 3 : 1) / 4, 400)); };
        const auto zone = [&] { // la moitié éclairée, dans les coordonnées des onglets
            for (auto *w : barre(f, 0)->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
                if (w->isVisible() && w->testAttribute(Qt::WA_TransparentForMouseEvents))
                    return w->geometry();
            return QRect();
        };
        const QStringList tous{"A", "B", "C", "D"};
        const int large = barre(f, 0)->width(), haut = barre(f, 0)->tabBar()->height();

        // À droite.
        auto *b = f.ouvrir(d("B.pdf"));
        QTRY_VERIFY(b->estCharge());
        b->allerA({2, 0.3});
        const auto la = b->position();
        tirer(f, 0, 1, pages(1));
        QCOMPARE(reperes(f), 2);
        QCOMPARE(zone(), QRect(large / 2, haut, large - large / 2, barre(f, 0)->height() - haut));
        QVERIFY(!f.enDeux());
        QCOMPARE(noms(f, 0), tous); // rien n'a bougé tant qu'il n'est pas lâché
        QTest::mouseMove(f.windowHandle(), pages(0)); // la moitié suit la souris
        QCOMPARE(zone(), QRect(0, haut, large / 2, barre(f, 0)->height() - haut));
        QTest::mouseMove(f.windowHandle(), pages(1));
        lacher(f, pages(1));
        QCOMPARE(reperes(f), 0);
        QVERIFY(f.enDeux() && icone(f)->isChecked());
        QCOMPARE(noms(f, 0), (QStringList{"A", "C", "D"}));
        QCOMPARE(noms(f, 1), QStringList{"B"});
        QCOMPARE(f.montre(0)->chemin(), d("C.pdf"));
        QCOMPARE(f.affiche(), b);
        QCOMPARE(f.coteActif(), 1);
        QVERIFY(b->isAncestorOf(QApplication::focusWidget()));
        QVERIFY(ongletOrange(f, 1) && !ongletOrange(f, 0));
        QTRY_VERIFY(luDesDeuxCotes(f));
        QCOMPARE(b->position().page, la.page);
        QVERIFY(std::abs(b->position().decalage - la.decalage) < 0.02);
        QVERIFY(std::abs(b->width() - (pdf(f, 0)->width() - 289 * pdf(f, 0)->sommaireMontre() + 289 * b->sommaireMontre())) < 12); // pages de même largeur
        // Coupée, tirer vers ses propres pages ne propose plus rien.
        const QStringList g = noms(f, 0);
        const QPoint dessous = barre(f, 0)->tabBar()->mapTo(&f, barre(f, 0)->tabBar()->tabRect(0).center()) + QPoint(0, 400);
        tirer(f, 0, 0, dessous);
        QCOMPARE(reperes(f), 0);
        lacher(f, dessous);
        QCOMPARE(noms(f, 0), g);
        clic(f, icone(f));

        // À gauche : les autres vont en face. Le dernier de la barre découvre celui d'avant.
        QCOMPARE(noms(f, 0), (QStringList{"A", "C", "D", "B"}));
        glisser(f, 0, 3, pages(0));
        QCOMPARE(noms(f, 0), QStringList{"B"});
        QCOMPARE(noms(f, 1), (QStringList{"A", "C", "D"}));
        QCOMPARE(f.affiche(), b);
        QCOMPARE(f.coteActif(), 0);
        QCOMPARE(f.montre(1)->chemin(), d("D.pdf"));
        QTRY_VERIFY(luDesDeuxCotes(f));
        clic(f, icone(f));
        const QStringList l = noms(f, 0);

        // Renoncer : Échap, remonter dans la barre, ou lâcher hors des pages.
        tirer(f, 0, 0, pages(1));
        QTest::keyClick(f.windowHandle(), Qt::Key_Escape);
        QCOMPARE(reperes(f), 0);
        lacher(f, pages(1));
        QVERIFY(!f.enDeux());
        QCOMPARE(noms(f, 0), l);
        tirer(f, 0, 0, pages(1));
        QCOMPARE(reperes(f), 2);
        QTest::mouseMove(f.windowHandle(), surLaBarre(f, 0, 0));
        QCOMPARE(reperes(f), 0);
        lacher(f, surLaBarre(f, 0, 0));
        QVERIFY(!f.enDeux());
        QCOMPARE(noms(f, 0), l);
        QTest::qWait(300);
        tirer(f, 0, 0, pages(1));
        QTest::mouseMove(f.windowHandle(), QPoint(100, 500)); // sur les dossiers
        QCOMPARE(reperes(f), 0);
        lacher(f, QPoint(100, 500));
        QVERIFY(!f.enDeux());
        QTest::qWait(300);
        // Vers le haut, ou à peine vers le bas : l'onglet reste dans sa barre.
        QStringList m = noms(f, 0);
        glisser(f, 0, 0, QPoint(surLaBarre(f, 0, 0).x(), 1));
        QCOMPARE(noms(f, 0), m);
        QTest::qWait(300);
        const QPoint bas(surLaBarre(f, 0, 3).x() + 100, barre(f, 0)->tabBar()->mapTo(&f, QPoint(0, haut + 12)).y());
        tirer(f, 0, 0, bas);
        QCOMPARE(reperes(f), 0);
        lacher(f, bas);
        m.move(0, 3);
        QCOMPARE(noms(f, 0), m);
        QVERIFY(!f.enDeux());
        QTest::qWait(300);
        // Coupée au clavier pendant le geste.
        tirer(f, 0, 0, pages(1));
        QTest::keyClick(f.windowHandle(), Qt::Key_V, Qt::ShiftModifier);
        QVERIFY(f.enDeux());
        QCOMPARE(reperes(f), 0);
        const QStringList dg = noms(f, 0), dd = noms(f, 1);
        lacher(f, pages(1));
        QCOMPARE(noms(f, 0), dg);
        QCOMPARE(noms(f, 1), dd);
        QCOMPARE(f.nbOnglets(), 4);
        QCOMPARE(f.messages, QStringList());
    }

    // S'il n'y a qu'un onglet : le même fichier des deux côtés.
    void couperSeul_data()
    {
        QTest::addColumn<QString>("nom");
        QTest::addColumn<int>("moitie");
        for (const char *n : {"A", "Catalogue"})
            for (int m : {0, 1})
                QTest::addRow("%s, %s", n, m ? "à droite" : "à gauche") << n << m;
    }
    void couperSeul()
    {
        QFETCH(QString, nom);
        QFETCH(int, moitie);
        FenetreTest f;
        ouvrirCoffre(f);
        choisir(f, nom);
        Onglet *o = f.affiche();
        if (auto *p = qobject_cast<OngletPdf *>(o)) {
            QTRY_VERIFY(p->estCharge());
            p->allerA({2, 0.3});
        } else {
            QTRY_VERIFY(static_cast<OngletMarkdown *>(o)->estCharge());
        }
        auto *b = barre(f, 0);
        glisser(f, 0, 0, b->mapTo(&f, QPoint(b->width() * (moitie ? 3 : 1) / 4, 400)));
        QVERIFY(f.enDeux());
        QCOMPARE(fichiers(f, 0), QStringList{nom});
        QCOMPARE(fichiers(f, 1), QStringList{nom});
        QCOMPARE(f.montre(moitie), o); // celui qu'on a tiré est là où on l'a lâché
        QCOMPARE(f.affiche(), o);
        QVERIFY(o->isAncestorOf(QApplication::focusWidget()));
        QTRY_VERIFY(luDesDeuxCotes(f));
        if (auto *p = pdf(f, !moitie)) {
            QCOMPARE(p->position().page, 2);
            QCOMPARE(static_cast<OngletPdf *>(o)->position().page, 2);
            QVERIFY(!p->sommaireMontre());
        }
        f.pdfPrecedent(); // rien d'autre n'a été consulté
        QCOMPARE(f.affiche(), o);
        clic(f, icone(f));
        QCOMPARE(fichiers(f, 0), (QStringList{nom, nom}));
        QCOMPARE(f.affiche(), o);
    }

    // La fenêtre scindée, annulée puis reprise, retrouve l'autre côté.
    void retrouverLaDivision()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        const auto fermerOnglet = [&](const QString &n) { emit barre(f, 0)->tabCloseRequested(int(fichiers(f, 0).indexOf(n))); };
        const auto montre = [&](int c) { return f.montre(c) ? QFileInfo(f.montre(c)->chemin()).completeBaseName() : QString(); };
        const auto choisirOnglet = [&](int c, int i) { clic(f, barre(f, c)->tabBar(), barre(f, c)->tabBar()->tabRect(i).center()); };
        choisir(f, "A");
        choisir(f, "B");
        clic(f, icone(f));
        QVERIFY(f.enDeux() && !f.montre(1)); // la première fois, rien à retrouver
        clic(f, icone(f));
        clic(f, icone(f));
        QVERIFY(f.enDeux() && !f.montre(1));
        choisir(f, "C");
        choisir(f, "D");
        choisir(f, "annexe été à 2");
        choisirOnglet(1, 1);
        QTRY_VERIFY(luDesDeuxCotes(f));
        auto *dd = pdf(f, 1);
        dd->allerA({3, 0});
        dd->vue()->definirZoom(0.9);
        choisirOnglet(0, 0);
        const QStringList gauche{"A", "B"}, droite{"C", "D", "annexe été à 2"};
        QCOMPARE(noms(f, 1), droite);

        // Tels quels, plusieurs fois, par l'icône ou au clavier.
        for (int i = 0; i < 2; ++i) {
            QTest::keyClick(f.windowHandle(), Qt::Key_V, Qt::ShiftModifier);
            QVERIFY(!f.enDeux());
            QCOMPARE(noms(f, 0), gauche + droite);
            i ? clic(f, icone(f)) : QTest::keyClick(f.windowHandle(), Qt::Key_V, Qt::ShiftModifier);
            QVERIFY(f.enDeux() && icone(f)->isChecked());
            QCOMPARE(noms(f, 0), gauche);
            QCOMPARE(noms(f, 1), droite);
            QCOMPARE(f.montre(1), dd);
            QCOMPARE(montre(0), QString("A"));
            QCOMPARE(f.coteActif(), 0); // celui qu'on lit reste actif
            QVERIFY(f.affiche()->isAncestorOf(QApplication::focusWidget()));
            QVERIFY(ongletOrange(f, 0) && !ongletOrange(f, 1));
            QTRY_VERIFY(luDesDeuxCotes(f));
            QCOMPARE(dd->position().page, 3);
            QCOMPARE(dd->vue()->zoom(), 0.9);
        }

        // Ce qu'on lit reste sous les yeux, même si un autre était affiché de ce côté.
        clic(f, icone(f));
        choisir(f, "C");
        clic(f, icone(f));
        QCOMPARE(noms(f, 1), droite);
        QCOMPARE(montre(1), QString("C"));
        QCOMPARE(f.coteActif(), 1);
        QCOMPARE(montre(0), QString("A"));
        choisirOnglet(1, 1);

        // Un fichier ouvert entre-temps reste à gauche ; un fermé ne revient pas ; fermé puis rouvert, si.
        clic(f, icone(f));
        choisir(f, "Catalogue");
        fermerOnglet("C");
        clic(f, icone(f));
        QCOMPARE(noms(f, 0), (QStringList{"A", "B", "Catalogue"}));
        QCOMPARE(noms(f, 1), (QStringList{"D", "annexe été à 2"}));
        QCOMPARE(montre(1), QString("D"));
        clic(f, icone(f));
        fermerOnglet("annexe été à 2");
        choisir(f, "annexe été à 2");
        clic(f, icone(f));
        QCOMPARE(noms(f, 1), (QStringList{"D", "annexe été à 2"}));
        QCOMPARE(montre(1), QString("annexe été à 2"));
        choisirOnglet(1, 0);

        // Tous fermés : celui qui était affiché revient, à sa page et comme il était.
        QTRY_VERIFY(luDesDeuxCotes(f));
        f.courant()->basculerDouble();
        QTRY_VERIFY(f.courant()->estCharge());
        f.courant()->moitie(0)->allerA({1, 0});
        f.courant()->moitie(1)->allerA({4, 0});
        clic(f, icone(f));
        fermerOnglet("annexe été à 2");
        fermerOnglet("D");
        const int n = f.nbOnglets();
        Onglet *lu = f.affiche();
        clic(f, icone(f));
        QCOMPARE(f.nbOnglets(), n + 1);
        QCOMPARE(noms(f, 1), QStringList{"D"});
        QCOMPARE(f.affiche(), lu);
        QCOMPARE(f.coteActif(), 0);
        QTRY_VERIFY(luDesDeuxCotes(f));
        QVERIFY(pdf(f, 1)->doubleVue());
        QTRY_COMPARE(pdf(f, 1)->moitie(0)->position().page, 1);
        QTRY_COMPARE(pdf(f, 1)->moitie(1)->position().page, 4);

        // Le côté vidé onglet par onglet, à la main : le dernier qui y était.
        choisirOnglet(1, 0);
        QTest::keyClick(f.windowHandle(), Qt::Key_W, Qt::ControlModifier);
        QVERIFY(!f.enDeux());
        clic(f, icone(f));
        QCOMPARE(noms(f, 1), QStringList{"D"});
        // En glissant.
        glisser(f, 1, 0, surLesPages(f, 0));
        QVERIFY(!f.enDeux());
        QVERIFY(noms(f, 0).contains("D"));
        clic(f, icone(f));
        QCOMPARE(noms(f, 1), QStringList{"D"});
        QVERIFY(!noms(f, 0).contains("D"));

        // Plus rien à gauche : celui qui y était affiché revient aussi.
        clic(f, icone(f));
        while (f.nbOnglets() > 1)
            fermerOnglet(fichiers(f, 0).first());
        QCOMPARE(noms(f, 0), QStringList{"D"});
        clic(f, icone(f));
        QCOMPARE(noms(f, 1), QStringList{"D"});
        QCOMPARE(f.nbOnglets(), 2);
        QCOMPARE(f.coteActif(), 1);

        // Le fichier a disparu : la droite attend, sans message.
        clic(f, icone(f));
        fermerOnglet("D");
        QVERIFY(QFile::rename(d("D.pdf"), d("D.pdf") + ".ailleurs"));
        clic(f, icone(f));
        const bool attend = f.enDeux() && !f.montre(1);
        clic(f, icone(f));
        QVERIFY(QFile::rename(d("D.pdf") + ".ailleurs", d("D.pdf")));
        QVERIFY(attend);
        clic(f, icone(f)); // rien n'est oublié pour autant
        QCOMPARE(noms(f, 1), QStringList{"D"});
        QCOMPARE(f.messages, QStringList());

        // Le coffre repris « à zéro » : la mémoire aussi.
        f.ouvrirCoffre(*Coffres::trouver("livres"), true);
        QCOMPARE(f.nbOnglets(), 0);
        QTRY_VERIFY(element(f, "A"));
        choisir(f, "A");
        clic(f, icone(f));
        QVERIFY(f.enDeux() && !f.montre(1));
    }

    // Le même fichier des deux côtés, chacun à sa page.
    void retrouverLesCopies()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        choisir(f, "A");
        QTRY_VERIFY(f.courant()->estCharge());
        QVERIFY(ongletACote(f, 0, 0));
        QTRY_VERIFY(luDesDeuxCotes(f));
        auto *g = pdf(f, 0), *dr = pdf(f, 1);
        g->allerA({1, 0});
        dr->allerA({4, 0});
        clic(f, icone(f));
        clic(f, icone(f));
        QCOMPARE(pdf(f, 0), g);
        QCOMPARE(pdf(f, 1), dr);
        clic(f, icone(f));
        emit barre(f, 0)->tabCloseRequested(1);
        QCOMPARE(f.affiche(), g);
        QCOMPARE(noms(f, 0), QStringList{"A"});
        clic(f, icone(f));
        QTRY_VERIFY(luDesDeuxCotes(f));
        QCOMPARE(pdf(f, 0), g);
        QCOMPARE(g->position().page, 1);
        QTRY_COMPARE(pdf(f, 1)->position().page, 4);
        QVERIFY(noms(f, 0) != noms(f, 1) && noms(f, 1)[0].startsWith("A · p. "));
    }

    // « Reprendre » garde aussi cette mémoire.
    void reprendreLaDivision_data()
    {
        QTest::addColumn<bool>("ferme"); // les onglets de droite, avant de quitter
        QTest::newRow("ouverts") << false;
        QTest::newRow("fermés") << true;
    }
    void reprendreLaDivision()
    {
        QFETCH(bool, ferme);
        Seance::instance().demarrer();
        {
            FenetreTest f;
            ouvrirCoffre(f);
            for (const char *n : {"A", "Catalogue"})
                choisir(f, n);
            QVERIFY(aCote(f, "B"));
            choisir(f, "C");
            QTRY_VERIFY(luDesDeuxCotes(f));
            f.courant()->allerA({3, 0});
            clic(f, icone(f));
            choisir(f, "D");
            if (ferme)
                for (int i : {3, 2}) // C, puis B
                    emit barre(f, 0)->tabCloseRequested(i);
            f.close();
        }
        for (int i = 0; i < 2; ++i) { // par « Reprendre », puis en rouvrant le coffre
            Seance::instance().demarrer();
            FenetreTest f;
            f.show();
            if (i == 0)
                f.reprendre();
            else
                f.ouvrirCoffre(*Coffres::trouver("livres"));
            QVERIFY(!f.enDeux());
            QCOMPARE(noms(f, 0), ferme ? (QStringList{"A", "Catalogue", "D"}) : (QStringList{"A", "Catalogue", "B", "C", "D"}));
            QTRY_VERIFY(f.courant()->estCharge());
            if (i == 1) {
                clic(f, icone(f));
                QCOMPARE(noms(f, 0), (QStringList{"A", "Catalogue", "D"}));
                QCOMPARE(noms(f, 1), ferme ? QStringList{"C"} : (QStringList{"B", "C"}));
                QCOMPARE(f.montre(1)->chemin(), d("C.pdf"));
                QCOMPARE(f.affiche()->chemin(), d("D.pdf"));
                QTRY_VERIFY(luDesDeuxCotes(f));
                QTRY_COMPARE(pdf(f, 1)->position().page, 3);
            }
            QCOMPARE(f.messages, QStringList());
            f.close();
        }
        Seance::instance().demarrer();
    }

    // Le même PDF dans plusieurs onglets, chacun à sa page.
    void memePdfPlusieursFois()
    {
        const auto page = [](const OngletPdf *o) { return " · p. " + o->vue()->infos().etiquettes.value(o->vue()->pageCourante()); };
        const auto avancement = [&] { return Fiches::instance().de(d("A.pdf")).page; };
        FenetreTest f;
        ouvrirCoffre(f);
        choisir(f, "B");
        choisir(f, "A");
        auto *a = f.courant();
        QTRY_VERIFY(a->estCharge());
        a->allerA({2, 0});
        QCOMPARE(noms(f, 0), (QStringList{"B", "A"})); // ouvert une fois : son nom seul
        clic(f, icone(f));
        choisir(f, "A");
        auto *a2 = pdf(f, 1);
        QTRY_VERIFY(a2->estCharge());
        QCOMPARE(a2->position().page, 2);
        QTest::keyClick(f.windowHandle(), Qt::Key_N);
        QCOMPARE(a2->position().page, 3);
        QCOMPARE(a->position().page, 2); // chacun à sa page
        QTRY_COMPARE(noms(f, 1), QStringList{"A" + page(a2)});
        QCOMPARE(noms(f, 0), (QStringList{"B", "A" + page(a)}));
        QVERIFY(noms(f, 0)[1] != noms(f, 1)[0]);
        QTRY_COMPARE(avancement(), 3); // celui qu'on lit
        a2->vue()->definirZoom(1.4);
        QVERIFY(a->vue()->zoom() != 1.4);

        // La division annulée : les deux restent, dans la même barre.
        clic(f, icone(f));
        QCOMPARE(noms(f, 0), (QStringList{"B", "A" + page(a), "A" + page(a2)}));
        QCOMPARE(f.affiche(), a2);
        clic(f, barre(f, 0)->tabBar(), barre(f, 0)->tabBar()->tabRect(1).center());
        QCOMPARE(f.affiche(), a);
        QCOMPARE(avancement(), 2);
        choisir(f, "B");
        choisir(f, "A"); // le dernier lu
        QCOMPARE(f.affiche(), a);
        clic(f, barre(f, 0)->tabBar(), barre(f, 0)->tabBar()->tabRect(2).center());
        choisir(f, "B");
        choisir(f, "A");
        QCOMPARE(f.affiche(), a2);
        choisir(f, "A"); // déjà affiché : il y reste
        QCOMPARE(f.affiche(), a2);
        QCOMPARE(f.nbOnglets(), 3);
        f.pdfPrecedent();
        f.pdfPrecedent();
        QCOMPARE(f.affiche(), a2); // l'historique distingue les deux
        // Un lien vers lui-même agit dans son propre onglet.
        PdfLien lien;
        lien.genre = PdfLien::AutrePdf;
        lien.cible = "A.pdf";
        lien.dest.page = 4;
        emit a2->lienActive(lien);
        QCOMPARE(a2->position().page, 4);
        QCOMPARE(a->position().page, 2);

        // Trois fois, puis de moins en moins : la page retenue est celle lue en dernier.
        QVERIFY(ongletACote(f, 0, 1));
        QTRY_VERIFY(luDesDeuxCotes(f));
        auto *a3 = pdf(f, 1);
        QCOMPARE(a3->position().page, 2);
        a3->allerA({5, 0});
        clic(f, barre(f, 0)->tabBar(), barre(f, 0)->tabBar()->tabRect(0).center()); // B
        // La molette sur l'autre côté compte comme une lecture, la largeur qui change non.
        clic(f, barre(f, 1)->tabBar(), barre(f, 1)->tabBar()->tabRect(0).center());
        clic(f, barre(f, 0)->tabBar(), barre(f, 0)->tabBar()->tabRect(2).center());
        QCOMPARE(f.affiche(), a2);
        f.resize(1500, 900);
        QTest::qWait(50);
        QVERIFY(a2->lu() > a3->lu());
        QCOMPARE(avancement(), a2->position().page);
        const QPoint p = a3->vue()->viewport()->mapTo(&f, QPoint(50, 200));
        QWheelEvent e(p, f.mapToGlobal(p), {}, {0, -120}, {}, {}, Qt::NoScrollPhase, false);
        QApplication::sendEvent(f.windowHandle(), &e);
        QCOMPARE(f.affiche(), a2);
        QVERIFY(a3->lu() > a2->lu());
        QCOMPARE(avancement(), a3->position().page);
        const int derniere = a3->position().page;
        const auto fermer = [&](Onglet *o) {
            for (int c : {0, 1})
                if (const int i = barre(f, c)->indexOf(o); i >= 0)
                    emit barre(f, c)->tabCloseRequested(i);
        };
        fermer(a3);
        QCOMPARE(noms(f, 0), (QStringList{"B", "A" + page(a), "A" + page(a2)}));
        PositionLecture l;
        QVERIFY(Lecture::lire(d("A.pdf"), l));
        QCOMPARE(l.page, derniere);
        fermer(a); // lu avant : n'efface pas la page du dernier
        QCOMPARE(noms(f, 0), (QStringList{"B", "A"})); // de nouveau seul
        QVERIFY(Lecture::lire(d("A.pdf"), l));
        QCOMPARE(l.page, f.affiche() == a2 ? l.page : derniere);
        clic(f, barre(f, 0)->tabBar(), barre(f, 0)->tabBar()->tabRect(1).center());
        fermer(a2);
        QVERIFY(Lecture::lire(d("A.pdf"), l));
        QCOMPARE(l.page, 4);
        choisir(f, "A");
        QTRY_VERIFY(f.courant()->estCharge());
        QCOMPARE(f.courant()->position().page, 4);
        QCOMPARE(f.messages, QStringList());
    }

    void memeMarkdownPlusieursFois()
    {
        QFile m(d("Catalogue.md"));
        QVERIFY(m.open(QIODevice::ReadOnly));
        const QByteArray avant = m.readAll();
        QTemporaryDir ailleurs;
        QFile l(ailleurs.filePath("Notes.md"));
        QVERIFY(l.open(QIODevice::WriteOnly));
        l.write("Avant tout titre.\n\n# Un & deux\n\n" + QByteArray("Texte.\n\n").repeated(60) + "## Trois\n\n" + QByteArray("Texte.\n\n").repeated(60));
        l.close();
        FenetreTest f;
        ouvrirCoffre(f);
        auto *a = f.ouvrirMarkdown(l.fileName());
        QTRY_VERIFY(a->estCharge());
        QCOMPARE(noms(f, 0), QStringList{"Notes"});
        a->allerAncre("Trois");
        QVERIFY(ongletACote(f, 0, 0));
        auto *b = qobject_cast<OngletMarkdown *>(f.montre(1));
        QVERIFY(b && b != a);
        QTRY_VERIFY(b->estCharge());
        QTRY_COMPARE(noms(f, 1), QStringList{"Notes · Trois"}); // au même endroit
        b->allerAncre("Un & deux");
        QTRY_COMPARE(noms(f, 1), QStringList{"Notes · Un && deux"});
        QTRY_COMPARE(noms(f, 0), QStringList{"Notes · Trois"});
        b->bordDocument(true);
        b->zoomer(true);
        QVERIFY(b->vue()->zoom() != a->vue()->zoom());
        // Un lien vers une autre partie agit dans son propre onglet.
        emit a->vue()->lienActive("Notes.md#Un & deux", true);
        QTRY_COMPARE(noms(f, 0), QStringList{"Notes · Un && deux"});
        QCOMPARE(f.nbOnglets(), 2);
        // Modifié dehors : les deux suivent ; fermer l'un n'arrête pas l'autre.
        const auto ecrire = [&](const QByteArray &t) {
            QVERIFY(l.open(QIODevice::Append));
            l.write(t);
            l.close();
        };
        ecrire("\n\nPremier ajout.\n");
        QTRY_VERIFY(a->vue()->toPlainText().contains("Premier ajout") && b->vue()->toPlainText().contains("Premier ajout"));
        QTest::keyClick(f.windowHandle(), Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(noms(f, 0), QStringList{"Notes"});
        ecrire("\n\nSecond ajout.\n");
        QTRY_VERIFY(static_cast<OngletMarkdown *>(f.affiche())->vue()->toPlainText().contains("Second ajout"));
        m.seek(0);
        QCOMPARE(m.readAll(), avant);
    }

    // « Reprendre » retrouve chaque onglet du même fichier à sa page.
    void reprendreLesCopies()
    {
        Seance::instance().demarrer();
        QStringList gauche, droite;
        {
            FenetreTest f;
            ouvrirCoffre(f);
            choisir(f, "A");
            QTRY_VERIFY(f.courant()->estCharge());
            f.courant()->allerA({1, 0});
            QVERIFY(aCote(f, "A"));
            QTRY_VERIFY(luDesDeuxCotes(f));
            f.courant()->allerA({4, 0});
            f.courant()->basculerDouble();
            QTRY_VERIFY(f.courant()->estCharge());
            f.courant()->moitie(0)->allerA({3, 0});
            choisir(f, "Catalogue");
            QTRY_VERIFY(static_cast<OngletMarkdown *>(f.affiche())->estCharge());
            QVERIFY(aCote(f, "Catalogue"));
            QTRY_VERIFY(static_cast<OngletMarkdown *>(f.affiche())->estCharge());
            glisser(f, 1, 0, surLaBarre(f, 0, 0)); // A, A, Catalogue | Catalogue
            QCOMPARE(fichiers(f, 0), (QStringList{"A", "A", "Catalogue"}));
            QCOMPARE(fichiers(f, 1), QStringList{"Catalogue"});
            QTRY_VERIFY(luDesDeuxCotes(f));
            clic(f, barre(f, 0)->tabBar(), barre(f, 0)->tabBar()->tabRect(1).center());
            QCOMPARE(f.courant()->position().page, 1);
            f.courant()->allerA({2, 0});
            QTest::qWait(80);
            gauche = noms(f, 0);
            droite = noms(f, 1);
            QVERIFY(gauche[0] != gauche[1]);
            f.close();
        }
        Seance::instance().demarrer();
        for (int i = 0; i < 2; ++i) { // par « Reprendre », puis en rouvrant le coffre
            FenetreTest f;
            f.show();
            if (i == 0)
                f.reprendre();
            else
                f.ouvrirCoffre(*Coffres::trouver("livres"));
            QCOMPARE(noms(f, 0), gauche); // même avant d'être lus
            QCOMPARE(noms(f, 1), droite);
            QTRY_VERIFY(luDesDeuxCotes(f));
            QTest::qWait(50);
            QCOMPARE(f.coteActif(), 0);
            QCOMPARE(barre(f, 0)->currentIndex(), 1);
            QCOMPARE(f.courant()->position().page, 2);
            QVERIFY(!f.courant()->doubleVue());
            clic(f, barre(f, 0)->tabBar(), barre(f, 0)->tabBar()->tabRect(0).center());
            QTRY_VERIFY(f.courant()->estCharge());
            QVERIFY(f.courant()->doubleVue());
            QCOMPARE(f.courant()->moitie(0)->position().page, 3);
            QCOMPARE(f.courant()->moitie(1)->position().page, 4);
            QVERIFY(!f.courant()->sommaireMontre());
            QCOMPARE(noms(f, 0), gauche);
            clic(f, barre(f, 0)->tabBar(), barre(f, 0)->tabBar()->tabRect(1).center());
            QCOMPARE(f.messages, QStringList());
            f.close();
        }
        // Une ancienne version, qui ne connaît pas « copies », et un fichier disparu entre-temps.
        Reglages::modifier("session.json", [](QJsonObject &o) {
            auto c = o[u"coffres"].toObject(), l = c[u"livres"].toObject();
            l.remove("copies");
            c["livres"] = l;
            o["coffres"] = c;
        });
        FenetreTest f;
        f.show();
        f.ouvrirCoffre(*Coffres::trouver("livres"));
        QCOMPARE(fichiers(f, 0), (QStringList{"A", "A", "Catalogue"}));
        QTRY_VERIFY(luDesDeuxCotes(f));
    }

    // Un PDF recompilé se recharge dans tous ses onglets, et son mot de passe n'est demandé qu'une fois.
    void copiesRechargeesEtProtegees()
    {
        QTemporaryDir ailleurs;
        const QString these = ailleurs.filePath("these.pdf"), secret = ailleurs.filePath("secret.pdf");
        QVERIFY(QFile::copy(DONNEES "/principal.pdf", these) && QFile::copy(DONNEES "/protege.pdf", secret));
        FenetreTest f;
        ouvrirCoffre(f);
        f.ouvrir(these);
        QVERIFY(ongletACote(f, 0, 0));
        QTRY_VERIFY(luDesDeuxCotes(f));
        auto *a = pdf(f, 0), *b = pdf(f, 1);
        const int avant = a->vue()->infos().nbPages();
        QFile::remove(these);
        QVERIFY(QFile::copy(DONNEES "/annexe été à 2.pdf", these));
        QTRY_VERIFY(a->vue()->infos().nbPages() != avant && b->vue()->infos().nbPages() == a->vue()->infos().nbPages());
        clic(f, icone(f));
        auto *s = f.ouvrir(secret);
        auto *champ = [&]() -> QLineEdit * {
            QLineEdit *r = nullptr;
            const bool la = QTest::qWaitFor([&] {
                for (auto *x : s->findChildren<QLineEdit *>())
                    if (x->isVisible() && x->echoMode() == QLineEdit::Password)
                        r = x;
                return r != nullptr;
            });
            return la ? r : nullptr;
        }();
        QVERIFY(champ);
        champ->setText("secret");
        QTest::keyClick(champ, Qt::Key_Return);
        QTRY_VERIFY(s->estCharge());
        QVERIFY(ongletACote(f, 0, barre(f, 0)->indexOf(s)));
        QTRY_VERIFY(pdf(f, 1)->estCharge()); // sans rien demander
        QCOMPARE(pdf(f, 1)->chemin(), secret);
    }

    // Une lecture plus ancienne n'efface pas une plus récente ; une date à venir ne bloque rien.
    void lectureLaPlusRecente()
    {
        const auto page = [&] { PositionLecture p; return Lecture::lire(d("D.pdf"), p) ? p.page : -1; };
        const auto ecrire = [&](int n, const QDateTime &vu) { PositionLecture p; p.page = n; p.vu = vu; Lecture::ecrire(d("D.pdf"), p); };
        const QDateTime t = QDateTime::currentDateTime();
        ecrire(5, t.addSecs(-10));
        ecrire(3, t.addSecs(-20));
        QCOMPARE(page(), 5);
        ecrire(4, t.addSecs(-10)); // le même onglet
        QCOMPARE(page(), 4);
        ecrire(6, {}); // maintenant
        QCOMPARE(page(), 6);
        ecrire(7, t.addDays(30)); // horloge déréglée
        ecrire(8, t.addSecs(5));
        QCOMPARE(page(), 8);
    }

    // Une lecture qui finit de l'autre côté ne prend pas le clavier.
    void lectureDeLAutreCote()
    {
        for (int i = 0; i < 12; ++i) {
            FenetreTest f;
            ouvrirCoffre(f);
            choisir(f, "A");
            QVERIFY(aCote(f, i % 2 ? "Catalogue" : "B"));
            f.montre(0)->isVisible() ? clic(f, barre(f, 0)->tabBar(), barre(f, 0)->tabBar()->tabRect(0).center()) : void();
            QCOMPARE(f.coteActif(), 0);
            QTRY_VERIFY(luDesDeuxCotes(f));
            QTest::qWait(30);
            QCOMPARE(f.coteActif(), 0);
            QTRY_VERIFY(pdf(f, 0)->vue()->hasFocus());
        }
    }

    // En rétrécissant, la fenêtre reste utilisable.
    // La barre de division s'arrête au milieu quand elle en est proche, et un trait l'y repère.
    void barreAuMilieu()
    {
        const auto souris = [](QEvent::Type type, QWidget *w, const QPoint &ecran, Qt::MouseButtons boutons) {
            QMouseEvent e(type, w->mapFromGlobal(ecran), ecran, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, boutons, {});
            QApplication::sendEvent(w, &e);
        };
        const auto essayer = [&](QSplitter *s, int milieu) {
            auto *prise = s->handle(1);
            auto *m = s->findChild<Milieu *>(QString(), Qt::FindDirectChildrenOnly);
            QVERIFY(m);
            const auto aller = [&](int gauche) { // en tirant la barre, sans la lâcher
                const QPoint ici = prise->mapToGlobal(prise->rect().center());
                souris(QEvent::MouseButtonPress, prise, ici, Qt::LeftButton);
                QVERIFY(!m->repere() || !m->repere()->isVisible()); // seulement quand elle bouge
                souris(QEvent::MouseMove, prise, ici + QPoint(gauche - s->sizes()[0], 0), Qt::LeftButton);
                QVERIFY(m->repere() && m->repere()->isVisible());
                const int x = m->repere()->mapTo(s->window(), QPoint(m->repere()->width() / 2, 0)).x();
                QCOMPARE(x, s->mapTo(s->window(), QPoint(milieu, 0)).x());
            };
            const auto lacher = [&] {
                souris(QEvent::MouseButtonRelease, prise, prise->mapToGlobal(prise->rect().center()), Qt::NoButton);
                QVERIFY(!m->repere()->isVisible());
            };
            const auto pres = [&](int gauche) { return std::abs(s->sizes()[0] - gauche) <= 2; }; // Qt décale une barre aussi fine en la prenant
            aller(milieu - 80);
            QVERIFY(pres(milieu - 80));
            lacher();
            for (const int ecart : {3 - Milieu::PORTEE, 5, Milieu::PORTEE - 3}) {
                aller(milieu + ecart);
                QCOMPARE(s->sizes()[0], milieu);
                lacher();
                aller(milieu + 60); // et en repart
                QVERIFY(pres(milieu + 60));
                lacher();
            }
            aller(milieu + Milieu::PORTEE + 4); // un peu trop loin
            QVERIFY(s->sizes()[0] > milieu + Milieu::PORTEE);
            lacher();
            QTest::mouseDClick(prise, Qt::LeftButton);
            QCOMPARE(s->sizes()[0], milieu);
            QVERIFY(!m->repere()->isVisible());
        };

        FenetreTest f;
        ouvrirCoffre(f);
        choisir(f, "A");
        clic(f, icone(f));
        choisir(f, "Catalogue");
        QTRY_VERIFY(f.montre(0) && f.montre(0)->estCharge() && f.montre(1) && f.montre(1)->estCharge());
        f.montrerArborescence(false); // de la place
        QTest::qWait(100);
        auto *coupe = qobject_cast<QSplitter *>(barre(f, 0)->parentWidget());
        QVERIFY(coupe);
        for (Onglet *o : {f.montre(0), f.montre(1)})
            if (o->sommaireMontre())
                o->basculerSommaire();
        const int total = coupe->sizes()[0] + coupe->sizes()[1];
        essayer(coupe, total - total / 2); // largeur impaire : un pixel de plus à gauche

        // Dans un document scindé, sommaire compris : les pages ont la même largeur.
        auto *a = pdf(f, 0);
        QVERIFY(a);
        f.mettreEnDeux(false);
        barre(f, 0)->setCurrentWidget(a);
        QTRY_VERIFY(a->isVisible());
        if (!a->sommaireMontre())
            a->basculerSommaire();
        a->basculerDouble();
        QTRY_VERIFY(a->moitie(1)->isVisible());
        QTest::qWait(200);
        auto *double_ = a->findChild<QSplitter *>(QString(), Qt::FindDirectChildrenOnly);
        essayer(double_, double_->sizes()[0]); // au départ, à parts égales
        QVERIFY(std::abs(a->moitie(0)->width() - a->moitie(1)->width()) <= 1);
        QCOMPARE(a->etatDouble()[u"part"].toDouble(), 0.5);
    }

    void fenetreEtroite()
    {
        FenetreTest f;
        ouvrirCoffre(f);
        choisir(f, "A");
        QVERIFY(aCote(f, "B"));
        QTRY_VERIFY(luDesDeuxCotes(f));
        pdf(f, 0)->basculerSommaire();
        pdf(f, 0)->basculerDouble();
        // Répété : la fenêtre ne connaît sa plus petite taille qu'un peu après chaque changement.
        const auto largeur = [&](int voulue) {
            f.resize(voulue, 700);
            return f.width();
        };
        QTRY_VERIFY(largeur(1000) <= 1300);
        f.montrerArborescence(false);
        QTRY_VERIFY(largeur(900) <= 1000);
        QTRY_VERIFY(pdf(f, 1)->vue()->width() > 150 && pdf(f, 0)->moitie(0)->width() > 150);
    }

    // Gestes au hasard, avant la fin des lectures : rien ne se perd.
    void auHasard()
    {
        const QStringList tout{"A", "B", "C", "D", "Catalogue", "annexe été à 2"};
        bool ok = false;
        const uint graine = qEnvironmentVariableIntValue("GRAINE", &ok);
        QRandomGenerator h(ok ? graine : 20261228);
        FenetreTest f;
        ouvrirCoffre(f);
        // La dernière fenêtre scindée, onglet par onglet : 0, celui affiché à gauche.
        struct Retenu { QPointer<Onglet> o; QString nom; bool affiche; };
        QVector<Retenu> retenus;
        const auto nomDe = [](const Onglet *o) { return QFileInfo(o->chemin()).completeBaseName(); };
        for (int i = 0; i < 600; ++i) {
            const QString n = tout[h.bounded(tout.size())];
            const int cote = h.bounded(2), geste = f.nbOnglets() > 9 ? 8 : h.bounded(15);
            QCoreApplication::processEvents(); // la fenêtre se dispose : sinon la souris viserait à côté
            // Ce que les règles annoncent : v, les fichiers de chaque côté.
            std::array<QStringList, 2> v{fichiers(f, 0), fichiers(f, 1)};
            bool deux = f.enDeux(), ordre = true;
            const auto ouvert = [&](const QString &x, int c) { if (!v[c].contains(x)) v[c] << x; };
            const auto vide = [&] { // un côté sans onglet disparaît
                if (deux && (v[0].isEmpty() || v[1].isEmpty()))
                    v = {v[0] + v[1], {}}, deux = false;
            };
            const int enFace = v[1].isEmpty() ? 1 : !f.coteActif();
            if (deux && !v[1].isEmpty()) {
                retenus = {{f.montre(0), nomDe(f.montre(0)), true}};
                for (int k = 0; k < barre(f, 1)->count(); ++k)
                    if (auto *o = static_cast<Onglet *>(barre(f, 1)->widget(k)))
                        retenus.append({o, nomDe(o), o == f.montre(1)});
            }
            QVector<Onglet *> tousAvant;
            for (int c : {0, 1})
                for (int k = 0; k < barre(f, c)->count(); ++k)
                    tousAvant << static_cast<Onglet *>(barre(f, c)->widget(k));
            if (qEnvironmentVariableIsSet("GESTES"))
                qInfo() << i << geste << n << cote << noms(f, 0) << noms(f, 1) << f.coteActif() << f.enDeux();
            switch (geste) {
            case 0:
            case 1:
            case 2:
                ouvert(n, deux && v[1].isEmpty() ? 1 : f.coteActif());
                choisir(f, n);
                break;
            case 3:
            case 4:
                if (f.affiche())
                    ouvert(n, enFace), deux = true;
                aCote(f, n);
                break;
            case 5:
                if (deux) {
                    v = {v[0] + v[1], {}};
                } else if (f.affiche() && !retenus.isEmpty()) { // chacun retourne de son côté
                    v = {};
                    for (int k = 0; k < tousAvant.size(); ++k)
                        v[std::any_of(retenus.begin() + 1, retenus.end(), [&](const Retenu &r) { return r.o == tousAvant[k]; })] << nomDe(tousAvant[k]);
                    for (const Retenu &r : std::as_const(retenus))
                        if (const int c = &r != &retenus.first(); r.affiche && v[c].isEmpty())
                            v[c] << r.nom;
                }
                deux = f.affiche() && !deux;
                clic(f, icone(f));
                break;
            case 6:
                if (barre(f, cote)->count() && barre(f, cote)->isVisible()) {
                    const int k = h.bounded(barre(f, cote)->count());
                    if (!visible(f, cote, k))
                        break;
                    ouvert(v[cote][k], v[1].isEmpty() ? 1 : !cote);
                    deux = true;
                    QVERIFY(ongletACote(f, cote, k));
                }
                break;
            case 7: if (barre(f, cote)->isVisible()) clic(f, barre(f, cote), {200, 400}); break;
            case 8:
                if (f.affiche()) {
                    const bool attend = deux && v[1].isEmpty();
                    v[f.coteActif()].removeAt(barre(f, f.coteActif())->currentIndex());
                    if (!attend || v[0].isEmpty())
                        vide();
                    QTest::keyClick(f.windowHandle(), Qt::Key_W, Qt::ControlModifier);
                }
                break;
            case 9: if (f.affiche()) QTest::keyClick(f.windowHandle(), Qt::Key_V); break;
            case 10: h.bounded(2) ? f.pdfPrecedent() : f.pdfSuivant(); break;
            case 11: QTest::qWait(h.bounded(8)); break;
            case 12:
            case 13: // d'un côté à l'autre, sur les onglets ou sur les pages
                if (deux && !v[cote].isEmpty()) {
                    const int k = h.bounded(v[cote].size()), rang = h.bounded(v[!cote].size() + 1);
                    const bool enHaut = h.bounded(2) && !v[!cote].isEmpty() && visible(f, !cote, std::min(rang, int(v[!cote].size()) - 1));
                    if (!visible(f, cote, k) || !visible(f, cote, 0))
                        break;
                    const QPoint ou = enHaut ? surLaBarre(f, !cote, rang) : surLesPages(f, !cote);
                    const QString x = v[cote].takeAt(k);
                    v[!cote].insert(enHaut ? rang : v[!cote].size(), x);
                    vide();
                    if (h.bounded(4) == 0) { // un aller et retour avant de le lâcher
                        tirer(f, cote, k, ou);
                        QTest::mouseMove(f.windowHandle(), surLaBarre(f, cote, 0));
                        QTest::mouseMove(f.windowHandle(), ou);
                        lacher(f, ou);
                    } else {
                        glisser(f, cote, k, ou);
                    }
                    QCOMPARE(f.affiche() ? QFileInfo(f.affiche()->chemin()).completeBaseName() : QString(), x);
                } else if (!deux && !v[0].isEmpty()) { // sous la barre
                    const int k = h.bounded(v[0].size());
                    if (!visible(f, 0, k) || !visible(f, 0, 0))
                        break;
                    auto *b = barre(f, 0);
                    const QPoint ou = b->mapTo(&f, QPoint(b->width() * (cote ? 3 : 1) / 4, 300 + h.bounded(200)));
                    const QString x = v[0].takeAt(k);
                    const QStringList autres = v[0].isEmpty() ? QStringList{x} : v[0];
                    v = cote ? std::array{autres, QStringList{x}} : std::array{QStringList{x}, autres};
                    deux = true;
                    glisser(f, 0, k, ou);
                    QCOMPARE(f.affiche(), tousAvant[k]);
                    QCOMPARE(f.coteActif(), cote);
                }
                break;
            case 14: // dans sa barre, ou lâché n'importe où
                if (!v[cote].isEmpty() && barre(f, cote)->isVisible()) {
                    const int k = h.bounded(v[cote].size()), rang = h.bounded(v[cote].size());
                    if (!visible(f, cote, k) || !visible(f, cote, rang))
                        break;
                    glisser(f, cote, k, h.bounded(2) ? QPoint(60, 500) : surLaBarre(f, cote, rang));
                    ordre = false;
                }
                break;
            }
            // Fermé puis rouvert, un fichier reprend sa place.
            for (int c : {0, 1})
                for (int k = 0; k < barre(f, c)->count(); ++k)
                    if (auto *o = static_cast<Onglet *>(barre(f, c)->widget(k)); o && !tousAvant.contains(o))
                        if (auto r = std::find_if(retenus.begin(), retenus.end(), [&](const Retenu &x) { return !x.o && x.nom == nomDe(o); }); r != retenus.end())
                            r->o = o;
            // Ce qui doit toujours être vrai.
            QCOMPARE(f.enDeux(), deux);
            for (int c : {0, 1}) {
                QStringList l = fichiers(f, c);
                if (!ordre) {
                    l.sort();
                    v[c].sort();
                }
                QCOMPARE(l, v[c]);
            }
            QCOMPARE(reperes(f), 0);
            if (i % 60 == 59)
                QTRY_VERIFY(croixEnPlace(f));
            const QStringList l = fichiers(f, 0) + fichiers(f, 1), t = noms(f, 0) + noms(f, 1);
            for (int k = 0; k < l.size(); ++k)
                QVERIFY2(l.count(l[k]) > 1 ? t[k].startsWith(l[k]) : t[k] == l[k], qPrintable(t[k]));
            QCOMPARE(f.nbOnglets() > 0, f.affiche() != nullptr);
            QVERIFY(f.enDeux() || noms(f, 1).isEmpty());
            QVERIFY(!f.enDeux() || !noms(f, 0).isEmpty());
            QCOMPARE(barre(f, 1)->isVisible(), f.enDeux());
            QCOMPARE(icone(f)->isChecked(), f.enDeux());
            QCOMPARE(icone(f)->isEnabled(), f.nbOnglets() > 0);
            if (f.affiche()) {
                QCOMPARE(f.affiche(), f.montre(f.coteActif()));
                auto *c = QApplication::focusWidget(); // le clavier est à l'onglet qu'on lit, sauf après un clic droit dans les dossiers
                QVERIFY2(c && (c == f.affiche() || f.affiche()->isAncestorOf(c) || c == f.arborescence()->arbre()), c ? c->metaObject()->className() : "nulle part");
                QVERIFY(f.windowTitle().startsWith(QFileInfo(f.affiche()->chemin()).completeBaseName()));
            }
        }
        QTRY_VERIFY(luDesDeuxCotes(f));
    }
};

QTEST_MAIN(TestDeux)
#include "test_deux.moc"
