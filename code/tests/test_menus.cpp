#include "interface/Fenetre.h"
#include "interface/Fiches.h"
#include "interface/Theme.h"
#include "pdf/PdfTravail.h"
#include "reglages/Fichier.h"
#include <QClipboard>
#include <QListWidget>
#include <QMenuBar>
#include <QScrollBar>
#include <QShortcut>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QWindow>
#include <QtTest>

class FenetreTest : public Fenetre
{
public:
    QStringList dehors, adresses;

protected:
    void ouvrirDehors(const QString &c, bool) override { dehors << c; }
    void ouvrirAdresse(const QString &a) override { adresses << a; }
};

// Barre de menu, avec la touche Alt qui la cache ou la montre, et menu du clic droit.
class TestMenus : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

public:
    ~TestMenus() override { delete &Fiches::instance(); } // avant d'effacer m_dir, où il écrit

private:
    static QMenu *menu(const Fenetre &f, const QString &nom)
    {
        for (auto *a : f.menuBar()->actions())
            if (a->text().remove(u'&') == nom) {
                emit a->menu()->aboutToShow();
                return a->menu();
            }
        return nullptr;
    }
    static QAction *entree(const Fenetre &f, const QString &nom, const QString &debut)
    {
        for (auto *a : menu(f, nom)->actions())
            if (!a->isSeparator() && a->text().startsWith(debut))
                return a;
        return nullptr;
    }
    // Comme le ferait le clavier : par la fenêtre, et non directement dans un élément.
    static void alt(Fenetre &f)
    {
        QTest::keyPress(f.windowHandle(), Qt::Key_Alt);
        QTest::keyRelease(f.windowHandle(), Qt::Key_Alt, Qt::AltModifier);
    }
    static OngletPdf *ouvrirPdf(Fenetre &f, const QString &nom = "principal.pdf")
    {
        auto *o = f.ouvrir(QStringLiteral(DONNEES "/") + nom);
        if (!QTest::qWaitFor([&] { return o->estCharge(); }))
            qFatal("PDF non lu");
        return o;
    }
    static void montrer(Fenetre &f)
    {
        f.resize(1200, 800);
        f.show();
        f.activateWindow();
        if (!QTest::qWaitForWindowActive(&f))
            qFatal("fenêtre inactive");
    }

    // Clic droit à cet endroit d'une vue ; déclenche l'entrée voulue. Rend les entrées :
    // « x » devant une option active, « - » devant une entrée grisée.
    static QStringList clicDroit(QWidget *vue, const QPoint &p, const QString &choix = {})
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
            r << (x->isSeparator() ? QStringLiteral("|") : (x->isChecked() ? "x " : x->isEnabled() ? "" : "- ") + x->text());
            if (!choix.isEmpty() && x->text().startsWith(choix))
                a = x;
        }
        if (a) // comme le ferait la souris
            QTest::mouseClick(m, Qt::LeftButton, {}, m->actionGeometry(a).center());
        else
            m->close();
        QTest::qWait(30);
        return r;
    }

private slots:
    void initTestCase()
    {
        qputenv("XDG_CONFIG_HOME", m_dir.path().toLocal8Bit());
        Theme::instance().demarrer();
    }
    void init() { Theme::instance().definirBarreMenu(true); }

    void toucheAlt()
    {
        Fenetre f, autre;
        montrer(autre);
        montrer(f);
        QVERIFY(f.menuBar()->isVisible()); // au départ
        QVERIFY(f.menuBar()->height() > 20 && f.menuBar()->mapTo(&f, QPoint()) == QPoint(0, 0));
        alt(f);
        QVERIFY(!f.menuBar()->isVisible() && !autre.menuBar()->isVisible());
        QVERIFY(!Reglages::lire("affichage.json")[u"barreMenu"].toBool(true)); // gardé
        {
            Fenetre g; // les suivantes aussi
            montrer(g);
            QVERIFY(!g.menuBar()->isVisible());
        }
        f.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&f));
        alt(f);
        QVERIFY(f.menuBar()->isVisible() && autre.menuBar()->isVisible());
    }

    // Alt sert aussi dans des raccourcis et avec la souris : la barre ne bouge pas.
    void altAvecAutreChose()
    {
        Fenetre f;
        montrer(f);
        auto *o = ouvrirPdf(f);
        auto *w = f.windowHandle();
        QTest::qWait(100); // le temps que le sommaire prenne sa place
        o->vue()->bordDocument(false);
        const int bas = o->vue()->verticalScrollBar()->value();
        QTest::keyClick(&f, Qt::Key_Home, Qt::ControlModifier);
        QCOMPARE(o->vue()->verticalScrollBar()->value(), 0);
        QTest::keyPress(w, Qt::Key_Alt);
        QTest::keyClick(w, Qt::Key_Left, Qt::AltModifier); // revenir en arrière
        QTest::keyRelease(w, Qt::Key_Alt, Qt::AltModifier);
        QVERIFY(f.menuBar()->isVisible());
        QCOMPARE(o->vue()->verticalScrollBar()->value(), bas);
        QTest::keyPress(w, Qt::Key_Alt);
        QTest::mouseClick(w, Qt::LeftButton, Qt::AltModifier, {600, 500});
        QTest::keyRelease(w, Qt::Key_Alt, Qt::AltModifier);
        QVERIFY(f.menuBar()->isVisible());
        QTest::keyPress(w, Qt::Key_Shift);
        QTest::keyPress(w, Qt::Key_Alt, Qt::ShiftModifier);
        QTest::keyRelease(w, Qt::Key_Alt, Qt::ShiftModifier | Qt::AltModifier);
        QTest::keyRelease(w, Qt::Key_Shift, Qt::ShiftModifier);
        QVERIFY(f.menuBar()->isVisible());
        for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) { // AltGr, que QTest ne sait pas simuler
            QKeyEvent e(type, Qt::Key_AltGr, Qt::NoModifier);
            QApplication::sendEvent(w, &e);
        }
        QVERIFY(f.menuBar()->isVisible());
        QTest::keyPress(w, Qt::Key_Alt); // changement de fenêtre au clavier : Alt est relâchée ailleurs
        Fenetre autre;
        montrer(autre);
        QTest::keyRelease(w, Qt::Key_Alt, Qt::AltModifier);
        QVERIFY(f.menuBar()->isVisible());
    }

    // Alt et une lettre ouvrent un menu, seulement si la barre est affichée.
    void altEtLettre()
    {
        Fenetre f;
        montrer(f);
        QTest::keyClick(f.windowHandle(), Qt::Key_F, Qt::AltModifier);
        QTRY_VERIFY(QApplication::activePopupWidget());
        QCOMPARE(QApplication::activePopupWidget(), static_cast<QWidget *>(menu(f, "Fichier")));
        QTest::keyClick(QApplication::activePopupWidget(), Qt::Key_Escape);
        QTRY_VERIFY(!QApplication::activePopupWidget());
        f.menuBar()->setActiveAction(nullptr);
        alt(f);
        QVERIFY(!f.menuBar()->isVisible());
        QTest::keyClick(f.windowHandle(), Qt::Key_F, Qt::AltModifier);
        QTest::qWait(50);
        QVERIFY(!QApplication::activePopupWidget());
        QVERIFY(!f.menuBar()->isVisible());
    }

    void pleinEcran()
    {
        Fenetre f;
        montrer(f);
        ouvrirPdf(f);
        f.basculerPleinEcran();
        QVERIFY(!f.menuBar()->isVisible());
        alt(f); // pour cette fois
        QVERIFY(f.menuBar()->isVisible());
        QVERIFY(Theme::instance().barreMenu());
        alt(f);
        QVERIFY(!f.menuBar()->isVisible());
        f.basculerPleinEcran();
        QVERIFY(f.menuBar()->isVisible());
    }

    // Chaque raccourci est dans un menu.
    void tousLesRaccourcis()
    {
        Fenetre f;
        QString tout;
        QStringList noms;
        for (auto *a : f.menuBar()->actions()) {
            noms << a->text().remove(u'&');
            for (auto *e : a->menu()->actions())
                tout += e->text() + u'\n';
        }
        QCOMPARE(noms, (QStringList{"Fichier", "Édition", "Affichage", "Déplacement", "Coffre", "Onglets", "Aide"}));
        for (const char *t : {"W", "F", "A", "+  ou  Ctrl++", "-  ou  Ctrl+-", "Ctrl+0", "D", "O", "C", "Ctrl+Gauche", "Ctrl+Droite", "Ctrl+I", "V", "F9", "F8", "F11", "Échap",
                              "N  ou  Ctrl+Page suivante", "P  ou  Ctrl+Page précédente", "Maj+Page suivante", "Maj+Page précédente", "Ctrl+L", "Alt+Gauche  ou  Alt+P",
                              "Alt+Droite  ou  Alt+N", "H", "J", "K", "L", "Espace  ou  Page suivante", "Retour arrière  ou  Maj+Espace  ou  Page précédente",
                              "Début  ou  Ctrl+Début", "Fin  ou  Ctrl+Fin", "Ctrl+F  ou  /", "Ctrl+G  ou  F3", "Ctrl+Maj+G  ou  Maj+F3", "Ctrl+C", "Ctrl+Maj+F", "F5", "Ctrl+R",
                              "Ctrl+O", "Ctrl+S", "Ctrl+P", "Alt+Entrée", "Ctrl+A", "Ctrl+Maj+T", "F1", "Ctrl+W", "Ctrl+Tab", "Ctrl+Maj+Tab", "Alt+Maj+Gauche", "Alt+Maj+Droite", "Alt+Début", "Ctrl+Q"})
            QVERIFY2(tout.contains(u'\t' + QString::fromUtf8(t) + u'\n'), t);
        QVERIFY(!tout.contains("ce PDF"));
        // Aucune touche en double, qui ne ferait plus rien.
        QSet<QString> vues;
        for (auto *s : f.findChildren<QShortcut *>(Qt::FindDirectChildrenOnly))
            for (const auto &k : s->keys()) {
                QVERIFY2(!vues.contains(k.toString()), qPrintable(k.toString()));
                vues << k.toString();
            }
    }

    // Les entrées agissent, et suivent ce qui est affiché.
    void entreesDesMenus()
    {
        Fenetre f;
        montrer(f);
        QVERIFY(!entree(f, "Affichage", "Largeur de la page")->isEnabled());
        QVERIFY(!entree(f, "Édition", "Chercher")->isEnabled());
        QVERIFY(!entree(f, "Coffre", "Actualiser")->isEnabled());
        QVERIFY(entree(f, "Coffre", "Nouveau coffre")->isEnabled());
        auto *v = ouvrirPdf(f)->vue();
        QVERIFY(entree(f, "Affichage", "Largeur de la page")->isChecked());
        entree(f, "Affichage", "Page entière")->trigger();
        QCOMPARE(v->mode(), PdfVue::PageEntiere);
        QVERIFY(entree(f, "Affichage", "Page entière")->isChecked() && !entree(f, "Affichage", "Largeur de la page")->isChecked());
        entree(f, "Affichage", "Largeur de la page")->trigger();
        entree(f, "Affichage", "Page double")->trigger();
        QVERIFY(v->deuxPages() && entree(f, "Affichage", "Page double")->isChecked());
        entree(f, "Affichage", "Page double")->trigger();
        entree(f, "Déplacement", "Page suivante")->trigger();
        QCOMPARE(v->pageCourante(), 1);
        entree(f, "Déplacement", "Première page")->trigger();
        const auto y = [v] { return v->verticalScrollBar()->value(); };
        QCOMPARE(y(), 0);
        entree(f, "Déplacement", "Défiler en bas")->trigger();
        QCOMPARE(y(), 50);
        entree(f, "Déplacement", "Écran suivant")->trigger();
        QTRY_VERIFY(y() > 300);
        entree(f, "Déplacement", "Écran précédent")->trigger();
        QTRY_COMPARE(y(), 50);
        QVERIFY(!entree(f, "Onglets", "Onglet suivant")->isEnabled());

        // Un markdown : les commandes des PDF sont grisées, les autres non.
        QFile m(m_dir.path() + "/note.md");
        QVERIFY(m.open(QIODevice::WriteOnly));
        m.write("# Titre\n\nUn mot.\n");
        m.close();
        auto *o = f.ouvrirMarkdown(m.fileName());
        QTRY_VERIFY(o->estCharge());
        QVERIFY(!entree(f, "Affichage", "Largeur de la page")->isEnabled() && !entree(f, "Déplacement", "Page suivante")->isEnabled());
        QVERIFY(entree(f, "Fichier", "Recharger ce fichier")->isEnabled());
        const double z = o->vue()->zoom();
        entree(f, "Affichage", "Agrandir")->trigger();
        QVERIFY(o->vue()->zoom() > z);
        QVERIFY(entree(f, "Affichage", "Sommaire")->isChecked());
        entree(f, "Affichage", "Sommaire")->trigger();
        QVERIFY(!o->sommaireMontre() && !entree(f, "Affichage", "Sommaire")->isChecked());
        o->vue()->selectAll();
        entree(f, "Édition", "Copier")->trigger();
        QCOMPARE(QApplication::clipboard()->text(), QString("Titre\nUn mot."));
        entree(f, "Onglets", "Fichier consulté précédemment")->trigger();
        QVERIFY(f.courant());
        QVERIFY(entree(f, "Onglets", "Fichier consulté ensuite")->isEnabled());
        entree(f, "Fichier", "Fermer l'onglet")->trigger();
        QCOMPARE(f.nbOnglets(), 1);
    }

    void menuCoffre()
    {
        QVERIFY(QDir().mkpath(m_dir.path() + "/livres"));
        Coffre c;
        c.nom = "Livres & notes";
        c.dossiers = {m_dir.path() + "/livres"};
        QVERIFY(Coffres::enregistrer(c));
        Fenetre f;
        montrer(f);
        const auto a = entree(f, "Coffre", "Livres && notes");
        QVERIFY(a && !a->isChecked());
        a->trigger();
        QCOMPARE(f.coffre().id, c.id);
        for (int i = 0; i < 3; ++i)
            QVERIFY(entree(f, "Coffre", "Livres && notes")->isChecked());
        int n = 0;
        for (auto *x : menu(f, "Coffre")->actions())
            n += x->text() == "Livres && notes";
        QCOMPARE(n, 1); // refaite à chaque ouverture, sans doublon
        QVERIFY(entree(f, "Coffre", "Modifier")->isEnabled() && entree(f, "Coffre", "Actualiser")->isEnabled());
    }

    void clicDroitPdf()
    {
        FenetreTest f;
        montrer(f);
        auto *o = ouvrirPdf(f);
        auto *v = o->vue();
        const QPoint vide(5, 5);
        const QStringList communs{"Chercher\tCtrl+F", "- Revenir en arrière\tAlt+Gauche", "- Avancer\tAlt+Droite", "x Sommaire\tF9", "|"};
        const QStringList propres{"Document scindé\tV", "x Largeur de la page\tW", "Page entière\tF", "Page double\tD", "- Pages impaires à gauche\tO",
                                  "Inverser la couleur des pages\tCtrl+I", "|",
                                  "Ouvrir le dossier qui contient le fichier"};
        QTRY_VERIFY(o->sommaireMontre());
        QTest::qWait(100);
        QCOMPARE(clicDroit(v->viewport(), vide), communs + propres);
        clicDroit(v->viewport(), vide, "Page entière");
        QCOMPARE(v->mode(), PdfVue::PageEntiere);
        clicDroit(v->viewport(), vide, "Largeur de la page");
        clicDroit(v->viewport(), vide, "Ouvrir le dossier");
        QCOMPARE(f.dehors, QStringList{DONNEES});
        clicDroit(v->viewport(), vide, "Sommaire");
        QVERIFY(!o->sommaireMontre());

        // Du texte sélectionné : le clic droit le garde, et propose de le copier.
        for (int y = 40; y < 700 && !v->aSelection(); y += 6)
            QTest::mouseDClick(v->viewport(), Qt::LeftButton, {}, {v->viewport()->width() / 2, y});
        QVERIFY(v->aSelection());
        const QString mot = v->texteSelectionne();
        QCOMPARE(clicDroit(v->viewport(), vide, "Copier").mid(0, 2), (QStringList{"Copier\tCtrl+C", "|"}));
        QTRY_COMPARE(QApplication::clipboard()->text(), mot);
        QTest::mouseClick(v->viewport(), Qt::LeftButton, {}, vide);
        QVERIFY(!v->aSelection());

        // Les liens : intérieur, web, puis un fichier.
        PdfTravail lecteur;
        QVector<PdfLien> liens;
        int page = -1;
        connect(&lecteur, &PdfTravail::charge, this, [&](const PdfInfos &infos) { lecteur.demanderLiens(page = infos.sommaire[1].dest.page); });
        connect(&lecteur, &PdfTravail::liensPrets, this, [&](int, const QVector<PdfLien> &l) { liens = l; });
        lecteur.charger(o->chemin());
        QTRY_COMPARE(liens.size(), 6);
        v->definirMode(PdfVue::PageEntiere);
        o->allerA({page, 0});
        QTest::qWait(200); // le temps que la vue lise ses liens
        const auto ou = [&](int i) {
            const QRect r = v->rectPage(page);
            return r.topLeft() + QPointF(liens[i].zone.center().x() * r.width(), liens[i].zone.center().y() * r.height()).toPoint();
        };
        const QPoint interne = ou(0), web = ou(1), fichier = ou(2);
        QVERIFY(v->viewport()->rect().contains(interne) && v->viewport()->rect().contains(fichier));
        QCOMPARE(clicDroit(v->viewport(), web, "Copier le lien").mid(0, 3), (QStringList{"Ouvrir le lien", "Copier le lien", "|"}));
        QCOMPARE(QApplication::clipboard()->text(), QString("https://example.org/page"));
        clicDroit(v->viewport(), web, "Ouvrir le lien");
        QCOMPARE(f.adresses, QStringList{"https://example.org/page"});
        clicDroit(v->viewport(), fichier, "Copier le lien");
        QCOMPARE(QApplication::clipboard()->text(), QString(DONNEES "/annexe été à 2.pdf"));
        QCOMPARE(clicDroit(v->viewport(), interne, "Ouvrir le lien").mid(0, 5),
                 (QStringList{"Ouvrir le lien", "Ouvrir à côté\tClic molette", "Ouvrir dans un nouvel onglet", "- Copier le lien", "|"}));
        QVERIFY(clicDroit(v->viewport(), vide).contains("Revenir en arrière\tAlt+Gauche")); // il y a où revenir

        v->definirMode(PdfVue::Largeur);
        // Document scindé : le menu agit sur la moitié où l'on clique.
        clicDroit(v->viewport(), vide, "Document scindé");
        QVERIFY(o->doubleVue());
        QTest::qWait(300);
        for (const int i : {0, 1}) {
            clicDroit(o->moitie(i)->viewport(), vide, i ? "Page entière" : "Page double");
            QCOMPARE(o->moitieActive(), i);
        }
        QVERIFY(o->moitie(0)->deuxPages() && !o->moitie(1)->deuxPages());
        QVERIFY(o->moitie(0)->mode() == PdfVue::Largeur && o->moitie(1)->mode() == PdfVue::PageEntiere);
        QVERIFY(clicDroit(o->moitie(0)->viewport(), vide, "Document scindé").contains("x Document scindé\tV"));
        QVERIFY(!o->doubleVue() && o->vue()->deuxPages()); // reste celle où l'on a cliqué
    }

    void clicDroitMarkdown()
    {
        QVERIFY(QDir().mkpath(m_dir.path() + "/notes/sous"));
        QVERIFY(QFile::copy(DONNEES "/lineaire.pdf", m_dir.path() + "/notes/sous/Radar.pdf"));
        QFile m(m_dir.path() + "/notes/liste.md");
        QVERIFY(m.open(QIODevice::WriteOnly));
        m.write("# Titre\n\nUn mot.\n\n[[Radar.pdf]]\n\n[[Absent.pdf]]\n\n[site](https://example.org/a)\n\n[[#Suite]]\n\n## Suite\n\nfin\n");
        m.close();
        FenetreTest f;
        montrer(f);
        Coffre c;
        c.nom = "Notes";
        c.dossiers = {m_dir.path() + "/notes"};
        QVERIFY(Coffres::enregistrer(c));
        f.ouvrirCoffre(c);
        auto *o = f.ouvrirMarkdown(m.fileName());
        QTRY_VERIFY(o->estCharge());
        QTest::qWait(100);
        auto *v = o->vue();
        const auto ou = [v](const QString &texte) {
            QTextCursor q = v->document()->find(texte);
            q.setPosition(q.selectionStart());
            return v->cursorRect(q).center() + QPoint(4, 0);
        };
        const QStringList entrees{"Chercher\tCtrl+F", "- Revenir en arrière\tAlt+Gauche", "- Avancer\tAlt+Droite", "x Sommaire\tF9", "|",
                                  "Longueur de ligne lisible", "|", "Modifier dans l'éditeur habituel", "Ouvrir le dossier qui contient le fichier"};
        QCOMPARE(clicDroit(v->viewport(), ou("Un mot")), entrees);
        clicDroit(v->viewport(), ou("Un mot"), "Longueur de ligne lisible");
        QVERIFY(Theme::instance().ligneLisible());
        QVERIFY(clicDroit(v->viewport(), ou("Un mot"), "Longueur de ligne lisible").contains("x Longueur de ligne lisible"));
        QVERIFY(!Theme::instance().ligneLisible());
        clicDroit(v->viewport(), ou("Un mot"), "Modifier");
        clicDroit(v->viewport(), ou("Un mot"), "Ouvrir le dossier");
        QCOMPARE(f.dehors, (QStringList{m.fileName(), m_dir.path() + "/notes"}));

        const QStringList lien{"Ouvrir le lien", "Copier le lien", "|"};
        QCOMPARE(clicDroit(v->viewport(), ou("site"), "Copier le lien").mid(0, 3), lien);
        QCOMPARE(QApplication::clipboard()->text(), QString("https://example.org/a"));
        clicDroit(v->viewport(), ou("Radar"), "Copier le lien");
        QTRY_COMPARE(QApplication::clipboard()->text(), m_dir.path() + "/notes/sous/Radar.pdf");
        clicDroit(v->viewport(), ou("Absent"), "Copier le lien");
        QTRY_COMPARE(QApplication::clipboard()->text(), QString("Absent.pdf"));
        QCOMPARE(clicDroit(v->viewport(), ou("Suite"), "Ouvrir le lien").mid(0, 3), (QStringList{"Ouvrir le lien", "- Copier le lien", "|"}));
        QVERIFY(clicDroit(v->viewport(), ou("Un mot")).contains("Revenir en arrière\tAlt+Gauche"));

        QTextCursor q = v->document()->find("mot");
        v->setTextCursor(q);
        QCOMPARE(clicDroit(v->viewport(), ou("Titre"), "Copier").mid(0, 2), (QStringList{"Copier\tCtrl+C", "|"}));
        QCOMPARE(QApplication::clipboard()->text(), QString("mot"));
        clicDroit(v->viewport(), ou("Radar"), "Ouvrir le lien");
        QTRY_VERIFY(f.courant());
        QCOMPARE(QFileInfo(f.courant()->chemin()).fileName(), QString("Radar.pdf"));
    }

    // La ligne grisée suit la souris dans toutes les listes.
    void survolDesListes()
    {
        QListWidget l;
        for (int i = 0; i < 10; ++i)
            l.addItem(QString("ligne %1").arg(i));
        l.resize(300, 400);
        l.show();
        QVERIFY(QTest::qWaitForWindowExposed(&l));
        for (const int voulue : {2, 5, 8, 1}) {
            QTest::mouseMove(l.windowHandle(), l.viewport()->mapTo(&l, l.visualItemRect(l.item(voulue)).center()));
            QTest::qWait(20);
            const QImage i = l.viewport()->grab().toImage();
            for (int k = 0; k < 10; ++k) {
                const QRect r = l.visualItemRect(l.item(k));
                QCOMPARE(i.pixelColor(200, r.center().y()) != i.pixelColor(200, 390), k == voulue);
            }
        }
    }
};

QTEST_MAIN(TestMenus)
#include "test_menus.moc"
