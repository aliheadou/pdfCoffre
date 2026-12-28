#include "coffre/Coffre.h"
#include "interface/Accueil.h"
#include "interface/Arborescence.h"
#include "interface/Fenetre.h"
#include "interface/Fiches.h"
#include "interface/Seance.h"
#include "interface/Theme.h"
#include "pdf/Vignettes.h"
#include "reglages/Fichier.h"
#include "reglages/Lecture.h"
#include "reglages/Session.h"
#include <QMenu>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QtTest>

class FenetreTest : public Fenetre
{
public:
    QStringList messages, questions, dehors;
    std::optional<Coffre> coffreSaisi;
    QString nomSaisi;
    bool reponse = true;

protected:
    void prevenir(const QString &t) override { messages << t; }
    void ouvrirDehors(const QString &c, bool) override { dehors << c; }
    bool confirmer(const QString &t, const QString &) override
    {
        questions << t;
        return reponse;
    }
    std::optional<Coffre> editerCoffre(const Coffre &) override { return coffreSaisi; }
    QString saisirNom(const QString &) override { return nomSaisi; }
};

class TestAccueil : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
public:
    ~TestAccueil() override { delete &Fiches::instance(); } // avant d'effacer m_dir, où il écrit

private:

    QString d(const QString &nom) const { return m_dir.path() + "/livres/" + nom; }
    void pdf(const QString &nom, const char *modele = "/principal.pdf") const
    {
        QVERIFY(QDir().mkpath(QFileInfo(d(nom)).path()));
        QFile::remove(d(nom));
        QVERIFY(QFile::copy(QString(DONNEES) + modele, d(nom)));
    }
    static Coffre coffre(const QString &nom, const QStringList &dossiers)
    {
        Coffre c;
        c.nom = nom;
        c.dossiers = dossiers;
        Coffres::enregistrer(c);
        return c;
    }
    static void lu(const QString &pdf, int minutes) // lu il y a tant de minutes
    {
        PositionLecture p;
        p.vu = QDateTime::currentDateTime().addSecs(-60 * minutes);
        Lecture::ecrire(pdf, p);
    }
    static QStringList noms(const QVector<Carte *> &l)
    {
        QStringList r;
        for (const auto *c : l)
            r << c->nom();
        return r;
    }
    static QTreeWidgetItem *enfant(const QTreeWidgetItem *i, const QString &nom)
    {
        for (int k = 0; i && k < i->childCount(); ++k)
            if (i->child(k)->text(0) == nom)
                return i->child(k);
        return nullptr;
    }
    static QVector<Fenetre *> fenetres()
    {
        QVector<Fenetre *> r;
        for (auto *w : QApplication::topLevelWidgets())
            if (auto *f = qobject_cast<Fenetre *>(w); f && f->isVisible())
                r << f;
        return r;
    }
    static Fenetre *fenetre(const QString &coffre)
    {
        for (auto *f : fenetres())
            if (f->coffre().nom == coffre)
                return f;
        return nullptr;
    }
    // Ouvre le menu du clic droit et déclenche l'entrée voulue.
    static QStringList menu(Carte *c, const QString &choix = {})
    {
        const QPoint p = c->mapTo(c->window(), c->rect().center());
        QTest::mousePress(c->window()->windowHandle(), Qt::RightButton, {}, p);
        QTest::mouseRelease(c->window()->windowHandle(), Qt::RightButton, {}, p);
        QTest::qWait(50);
        QStringList r;
        if (auto *m = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
            QAction *a = nullptr;
            for (auto *x : m->actions()) {
                if (!x->isSeparator())
                    r << x->text();
                if (!choix.isEmpty() && x->text().startsWith(choix))
                    a = x;
            }
            m->close();
            if (a)
                a->trigger();
        }
        return r;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", (m_dir.path() + "/config").toUtf8());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nulle/part"); // sans dépendre du bureau
        Theme::instance().demarrer(); // avec le style de l'application
        pdf("Optique/Ondes/Huygens.pdf");
        pdf("Optique/Lentilles.pdf");
        pdf("Radar/SAR.pdf");
        pdf("Radar/Speckle.pdf");
        pdf("Radar/Phase.pdf");
        pdf("Radar/Bandes.pdf");
    }
    void init()
    {
        QDir(Reglages::dossier()).removeRecursively();
        Seance::instance().demarrer();
    }

    void datesLisibles()
    {
        const QDateTime m(QDate(2026, 12, 26), QTime(18, 0));
        QCOMPARE(quand(m.addSecs(-3600), m), QString("aujourd'hui à 17:00"));
        QCOMPARE(quand(QDateTime(QDate(2026, 12, 25), QTime(9, 5)), m), QString("hier à 9:05"));
        QCOMPARE(quand(m.addDays(-3), m), QString("il y a 3 jours"));
        QCOMPARE(quand(m.addDays(-20), m), QString("le 6 décembre 2026"));
        QCOMPARE(quand(QDateTime(QDate(2026, 3, 1), QTime(9, 0)), m), QString("le 1er mars 2026"));
        QCOMPARE(quand(m.addDays(2), m), QString("le 28 décembre 2026")); // horloge déréglée
    }

    void accueilVide()
    {
        FenetreTest f;
        f.show();
        QVERIFY(f.surAccueil() && f.accueil()->isVisible());
        QVERIFY(!f.accueil()->boutonReprendre()->isVisible());
        QCOMPARE(f.accueil()->coffres().size(), 0);
        // « Nouveau coffre » : ouvert dans cette fenêtre.
        f.coffreSaisi = Coffre{};
        f.coffreSaisi->nom = "Optique";
        f.coffreSaisi->dossiers = {d("Optique")};
        f.nouveauCoffre();
        QVERIFY(!f.surAccueil());
        QVERIFY(f.arborescence()->isVisible());
        QCOMPARE(f.coffre().nom, QString("Optique"));
    }

    void cartesDesCoffres()
    {
        Coffre a = coffre("Optique", {d("Optique")}), b = coffre("Tout", {d("Optique"), d("Radar"), d("nulle part")});
        a.ouvert = QDateTime::currentDateTime().addDays(-1);
        Coffres::enregistrer(a);
        b.ouvert = QDateTime::currentDateTime().addDays(-3);
        Coffres::enregistrer(b);
        coffre("Neuf", {d("Radar")});
        lu(d("Optique/Lentilles.pdf"), 50);
        lu(d("Radar/SAR.pdf"), 10);
        lu(d("Radar/Speckle.pdf"), 20);
        lu(d("Radar/Phase.pdf"), 30);
        lu(d("Radar/Bandes.pdf"), 40);
        lu(d("disparu.pdf"), 1);
        FenetreTest f;
        f.resize(1200, 900);
        f.show();
        auto *x = f.accueil();
        QCOMPARE(noms(x->coffres()), (QStringList{"Optique", "Tout", "Neuf"})); // du plus récent au plus ancien
        QVERIFY(x->coffres()[0]->detail().startsWith("1 dossier · ouvert hier"));
        QCOMPARE(x->coffres()[1]->detail(), QString("3 dossiers · ouvert il y a 3 jours"));
        QCOMPARE(x->coffres()[2]->detail(), QString("1 dossier · jamais ouvert"));
        // Premières pages des trois derniers PDF lus dans chaque coffre.
        QCOMPARE(x->coffres()[0]->pdfs(), QStringList{d("Optique/Lentilles.pdf")});
        QCOMPARE(x->coffres()[1]->pdfs(), (QStringList{d("Radar/SAR.pdf"), d("Radar/Speckle.pdf"), d("Radar/Phase.pdf")}));
        QTRY_COMPARE(x->coffres()[1]->nbImages(), 3);
        // PDF récents : dans l'ordre, sans celui qui a disparu.
        QCOMPARE(noms(x->recents()), (QStringList{"SAR", "Speckle", "Phase", "Bandes", "Lentilles"}));
        QCOMPARE(x->recents()[0]->detail(), QString("Radar"));
        QTRY_COMPARE(x->recents()[4]->nbImages(), 1);

        // Clic : le coffre s'ouvre dans cette fenêtre.
        QTest::mouseClick(x->coffres()[1], Qt::LeftButton);
        QCOMPARE(f.coffre().nom, QString("Tout"));
        QVERIFY(!f.surAccueil() && f.arborescence()->isVisible());
        QCOMPARE(fenetres().size(), 1);
        // Retour à l'accueil : autre fenêtre, unique ; le coffre ouvert passe en tête.
        Fenetre *g = Fenetre::montrerAccueil();
        QVERIFY(g != &f && g->surAccueil());
        QCOMPARE(Fenetre::montrerAccueil(), g);
        QCOMPARE(noms(g->accueil()->coffres()).first(), QString("Tout"));
        // Coffre déjà ouvert : on montre sa fenêtre, et l'accueil se ferme.
        QPointer<Fenetre> p(g);
        QTest::mouseClick(g->accueil()->coffres()[0], Qt::LeftButton);
        QTRY_VERIFY(!p);
        QCOMPARE(fenetres().size(), 1);
    }

    void largeurDeLAccueil()
    {
        for (int i = 0; i < 9; ++i)
            coffre(QString("Un coffre au nom vraiment très long, numéro %1").arg(i), {d("Radar")});
        for (const char *n : {"Radar/SAR.pdf", "Radar/Speckle.pdf", "Radar/Phase.pdf", "Radar/Bandes.pdf"})
            lu(d(n), 1);
        FenetreTest f;
        f.show();
        for (const int l : {420, 700, 1000, 1600}) {
            f.resize(l, 700);
            QTest::qWait(30);
            const auto c = f.accueil()->coffres() + f.accueil()->recents();
            for (int i = 0; i < c.size(); ++i) {
                if (!c[i]->isVisible())
                    continue;
                QVERIFY(c[i]->x() == 0 || c[i]->geometry().right() < c[i]->parentWidget()->width());
                for (int k = 0; k < i; ++k)
                    QVERIFY(c[k]->parent() != c[i]->parent() || !c[k]->isVisible() || !c[k]->geometry().intersects(c[i]->geometry()));
            }
            // Une seule rangée de PDF récents ; tous les coffres.
            QVERIFY(f.accueil()->recents().first()->isVisible());
            QCOMPARE(f.accueil()->recents().last()->isVisible(), l >= 1000);
            QVERIFY(f.accueil()->coffres().last()->isVisible());
        }
    }

    void clavier()
    {
        coffre("A", {d("Radar")});
        coffre("B", {d("Optique")});
        FenetreTest f;
        f.show();
        QVERIFY(QTest::qWaitForWindowActive(&f));
        auto *c = f.accueil()->coffres()[1];
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Return);
        QCOMPARE(f.coffre().nom, c->nom());
        QTest::keyClick(&f, Qt::Key_Home, Qt::AltModifier); // accueil
        QCOMPARE(fenetres().size(), 2);
        QTest::keyClick(&f, Qt::Key_Q, Qt::ControlModifier); // tout quitter
        QTRY_COMPARE(fenetres().size(), 0);
    }

    void clicDroitSurUnCoffre()
    {
        coffre("Optique", {d("Optique")});
        const Coffre r = coffre("Radar", {d("Radar")});
        FenetreTest ouverte, f;
        ouverte.show();
        ouverte.definirCoffre(r); // ouvert dans une autre fenêtre
        f.resize(1200, 900);
        f.show();
        QVERIFY(QTest::qWaitForWindowActive(&f));
        const auto carte = [&](const QString &nom) {
            for (auto *c : f.accueil()->coffres())
                if (c->nom() == nom)
                    return c;
            return static_cast<Carte *>(nullptr);
        };
        QCOMPARE(menu(carte("Radar")), (QStringList{"Ouvrir", "Reprendre à zéro", "Renommer…", "Modifier…", "Retirer…"}));

        f.nomSaisi = "Télédétection & co";
        menu(carte("Radar"), "Renommer");
        QVERIFY(carte("Télédétection & co"));
        QCOMPARE(Coffres::trouver(r.id)->nom, QString("Télédétection & co"));
        QCOMPARE(ouverte.coffre().nom, QString("Télédétection & co")); // l'autre fenêtre suit
        QVERIFY(ouverte.windowTitle().contains("Télédétection & co"));
        f.nomSaisi = "   "; // renoncer
        menu(carte("Optique"), "Renommer");
        QVERIFY(carte("Optique"));

        f.coffreSaisi = Coffres::trouver(r.id);
        f.coffreSaisi->dossiers << d("Optique");
        menu(carte("Télédétection & co"), "Modifier");
        QCOMPARE(ouverte.arborescence()->arbre()->topLevelItemCount(), 2);
        QVERIFY(carte("Télédétection & co")->detail().startsWith("2 dossiers"));

        f.reponse = false;
        menu(carte("Optique"), "Retirer");
        QVERIFY(carte("Optique"));
        f.reponse = true;
        menu(carte("Optique"), "Retirer");
        QVERIFY(!carte("Optique"));
        QCOMPARE(Coffres::lister().size(), 1);
        QVERIFY(QFile::exists(d("Optique/Lentilles.pdf")));
        menu(carte("Télédétection & co"), "Retirer");
        QVERIFY(ouverte.surAccueil()); // plus de coffre, aucun PDF ouvert
    }

    void pdfRecents()
    {
        lu(d("Radar/SAR.pdf"), 5);
        lu(d("Optique/Lentilles.pdf"), 6);
        FenetreTest f;
        f.show();
        QVERIFY(QTest::qWaitForWindowActive(&f));
        QCOMPARE(menu(f.accueil()->recents()[1], "Ouvrir le dossier"), (QStringList{"Ouvrir", "Ouvrir le dossier qui le contient"}));
        QCOMPARE(f.dehors, QStringList{d("Optique")});
        QTest::mouseClick(f.accueil()->recents()[1], Qt::LeftButton);
        QCOMPARE(f.nbOnglets(), 1);
        QVERIFY(!f.surAccueil() && !f.arborescence()->isVisible()); // sans coffre : pas de panneau
        QTRY_VERIFY(f.courant()->estCharge());
        f.ouvrir(d("Radar/SAR.pdf"));
        QTRY_VERIFY(f.courant()->estCharge());
        f.ouvrir(d("Optique/Lentilles.pdf")); // simple retour à cet onglet
        // Fermer les onglets enregistre les pages sans changer l'ordre de consultation.
        QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(f.nbOnglets(), 1);
        QTest::qWait(20);
        QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        QVERIFY(f.surAccueil()); // dernier onglet fermé : retour à l'accueil
        QCOMPARE(f.accueil()->recents().size(), 2);
    }

    void ordreDeConsultation()
    {
        FenetreTest f;
        f.show();
        for (const char *n : {"Radar/SAR.pdf", "Radar/Phase.pdf", "Radar/Bandes.pdf"}) {
            f.ouvrir(d(n));
            QTRY_VERIFY(f.courant()->estCharge());
            QTest::qWait(20);
        }
        f.ouvrir(d("Radar/SAR.pdf"));
        f.close(); // enregistre les trois au même moment
        const auto l = Lecture::recents();
        QCOMPARE(l.size(), 3);
        QCOMPARE(l[0].first, d("Radar/SAR.pdf"));
        QCOMPARE(l[1].first, d("Radar/Bandes.pdf"));
        QCOMPARE(l[2].first, d("Radar/Phase.pdf"));
    }

    void ancienFormatDesDates()
    {
        // Ancien format : la date de lecture n'a pas les millisecondes.
        Reglages::modifier("lecture.json", [this](QJsonObject &o) {
            o[d("Radar/SAR.pdf")] = QJsonObject{{"page", 2}, {"vu", "2026-12-26T16:40:12"}};
            o[d("Radar/Phase.pdf")] = QJsonObject{{"page", 1}, {"vu", "2026-12-26T17:05:00"}};
        });
        lu(d("Radar/Bandes.pdf"), 0);
        const auto l = Lecture::recents();
        QCOMPARE(l.size(), 3);
        QVERIFY(std::all_of(l.begin(), l.end(), [](const auto &x) { return x.second.isValid(); }));
        QCOMPARE(l[1].first == d("Radar/Phase.pdf") || l[0].first == d("Radar/Phase.pdf"), true);
        FenetreTest f;
        f.show();
        QCOMPARE(f.accueil()->recents().size(), 3);
    }

    void vignettes()
    {
        pdf("v/bon.pdf");
        pdf("v/protege.pdf", "/protege.pdf");
        QFile faux(d("v/faux.pdf"));
        QVERIFY(faux.open(QIODevice::WriteOnly) && faux.write("pas un PDF") > 0);
        faux.close();
        QHash<QString, QImage> r;
        const auto demander = [&](const QString &p) {
            Vignettes v;
            QSignalSpy s(&v, &Vignettes::prete);
            v.demander(p);
            if (!s.wait())
                qFatal("vignette trop longue");
            return s[0][1].value<QImage>();
        };
        const QImage i = demander(d("v/bon.pdf"));
        QVERIFY(!i.isNull() && i.width() <= 300 && i.height() <= 400 && (i.width() >= 299 || i.height() >= 399));
        QVERIFY(QFile::exists(Vignettes::fichier(d("v/bon.pdf"))));
        QVERIFY(Vignettes::fichier(d("v/bon.pdf")).startsWith(Reglages::dossier() + "/vignettes/"));
        QCOMPARE(demander(d("v/bon.pdf")).size(), i.size()); // relue
        QVERIFY(demander(d("v/protege.pdf")).isNull());
        QVERIFY(demander(d("v/faux.pdf")).isNull());
        QVERIFY(demander(d("v/absent.pdf")).isNull());
        QCOMPARE(QDir(Reglages::dossier() + "/vignettes").entryList(QDir::Files).size(), 1); // rien pour les autres
        // PDF recompilé : la vignette est refaite.
        const QDateTime avant = QFileInfo(Vignettes::fichier(d("v/bon.pdf"))).lastModified();
        QTest::qWait(20);
        pdf("v/bon.pdf", "/annexe été à 2.pdf");
        QVERIFY(!demander(d("v/bon.pdf")).isNull());
        QVERIFY(QFileInfo(Vignettes::fichier(d("v/bon.pdf"))).lastModified() > avant);
        // Abandon : aucune réponse, et la fin n'attend pas.
        Vignettes v;
        QSignalSpy s(&v, &Vignettes::prete);
        for (int k = 0; k < 50; ++k)
            v.demander(d("Radar/SAR.pdf"));
        v.abandonner();
        QTest::qWait(150);
        QCOMPARE(s.size(), 0);
    }

    void reprendre()
    {
        const Coffre a = coffre("Optique", {d("Optique")}), b = coffre("Radar", {d("Radar"), d("Optique")});
        QSize taille;
        {
            FenetreTest f;
            f.show();
            f.resize(1010, 720);
            taille = f.size();
            f.definirCoffre(a);
            auto *racine = f.arborescence()->arbre()->topLevelItem(0);
            QTRY_VERIFY(enfant(racine, "Ondes"));
            enfant(racine, "Ondes")->setExpanded(true);
            QTRY_VERIFY(enfant(enfant(racine, "Ondes"), "Huygens"));
            auto *o = f.ouvrir(d("Optique/Ondes/Huygens.pdf"));
            QTRY_VERIFY(o->estCharge());
            o->allerA({3, 0});
            f.ouvrir(d("Optique/Lentilles.pdf"));
            f.ouvrir(d("Radar/SAR.pdf"));
            f.ouvrir(d("Optique/Lentilles.pdf")); // onglet affiché : le deuxième
            Fenetre *g = f.ouvrirCoffre(b);
            g->ouvrir(d("Radar/Phase.pdf"));
            g->montrerArborescence(false);
            QTRY_VERIFY(g->courant()->estCharge());
            QTest::keyClick(&f, Qt::Key_Q, Qt::ControlModifier);
            QTRY_COMPARE(fenetres().size(), 0);
        }
        // Lancement suivant.
        Seance::instance().demarrer();
        FenetreTest f;
        f.show();
        QVERIFY(f.surAccueil());
        auto *bouton = f.accueil()->boutonReprendre();
        QVERIFY(bouton->isVisible());
        QTest::mouseClick(bouton, Qt::LeftButton);
        QCOMPARE(fenetres().size(), 2);
        Fenetre *x = fenetre("Optique"), *y = fenetre("Radar");
        QVERIFY(x && y);
        QCOMPARE(x->size(), taille);
        QCOMPARE(x->nbOnglets(), 3);
        QCOMPARE(x->courant()->chemin(), d("Optique/Lentilles.pdf"));
        QTRY_VERIFY(x->courant()->estCharge());
        QVERIFY(x->arborescence()->isVisible());
        // Dossiers dépliés, niveau après niveau.
        QTRY_VERIFY(enfant(enfant(x->arborescence()->arbre()->topLevelItem(0), "Ondes"), "Huygens"));
        // Un onglet jamais affiché n'est lu que lorsqu'on y vient, et à sa page.
        auto *h = x->findChildren<OngletPdf *>().first();
        for (auto *o : x->findChildren<OngletPdf *>())
            if (o->chemin().endsWith("Huygens.pdf"))
                h = o;
        QTest::qWait(100);
        QVERIFY(!h->estCharge());
        QCOMPARE(x->ouvrir(d("Optique/Ondes/Huygens.pdf")), h);
        QTRY_VERIFY(h->estCharge());
        QCOMPARE(h->position().page, 3);
        // L'autre fenêtre, sans son panneau.
        QCOMPARE(y->nbOnglets(), 1);
        QVERIFY(!y->arborescence()->isVisible());
        QVERIFY(f.messages.isEmpty());
        // Proposé une seule fois.
        Fenetre *ac = Fenetre::montrerAccueil();
        QVERIFY(!ac->accueil()->boutonReprendre()->isVisible());
        QApplication::closeAllWindows();
    }

    // Un clic sur un coffre le rouvre comme il était, même s'il n'était pas de la dernière séance.
    void etatDeChaqueCoffre()
    {
        const Coffre a = coffre("Optique", {d("Optique")}), b = coffre("Radar", {d("Radar")});
        const auto clic = [](const Fenetre &f, const QString &nom) {
            for (auto *c : f.accueil()->coffres())
                if (c->nom() == nom)
                    return QTest::mouseClick(c, Qt::LeftButton);
            QFAIL("carte absente");
        };
        const auto carte = [](const Fenetre &f, const QString &nom) {
            for (auto *c : f.accueil()->coffres())
                if (c->nom() == nom)
                    return c;
            return static_cast<Carte *>(nullptr);
        };
        const auto lancer = [](FenetreTest &f) { // un nouveau lancement du programme
            Seance::instance().demarrer();
            f.resize(1200, 800);
            f.show();
            QVERIFY(QTest::qWaitForWindowActive(&f));
            QVERIFY(f.surAccueil());
        };
        const auto ondes = [](const Fenetre &f) { return enfant(f.arborescence()->arbre()->topLevelItem(0), "Ondes"); };
        {
            FenetreTest f;
            lancer(f);
            clic(f, "Optique");
            QCOMPARE(f.nbOnglets(), 0); // jamais ouvert
            QTRY_VERIFY(ondes(f));
            ondes(f)->setExpanded(true);
            auto *o = f.ouvrir(d("Optique/Ondes/Huygens.pdf"));
            QTRY_VERIFY(o->estCharge());
            o->allerA({3, 0});
            o = f.ouvrir(d("Optique/Lentilles.pdf"));
            QTRY_VERIFY(o->estCharge());
            o->basculerDouble();
            f.ouvrir(d("Optique/Ondes/Huygens.pdf")); // affiché : le premier
            f.close();
        }
        {
            FenetreTest f;
            lancer(f);
            clic(f, "Radar"); // l'autre seul : Optique n'est plus de la dernière séance
            QTRY_VERIFY(f.ouvrir(d("Radar/SAR.pdf"))->estCharge());
            f.montrerArborescence(false);
            f.close();
            QCOMPARE(Session::lire().size(), 1);
        }
        {
            FenetreTest f;
            lancer(f);
            clic(f, "Optique");
            QCOMPARE(f.coffre().id, a.id);
            QCOMPARE(f.size(), QSize(1200, 800)); // la fenêtre ne bouge pas
            QCOMPARE(f.nbOnglets(), 2);
            QCOMPARE(f.courant()->chemin(), d("Optique/Ondes/Huygens.pdf"));
            QTRY_VERIFY(f.courant()->estCharge());
            QCOMPARE(f.courant()->position().page, 3);
            QTRY_VERIFY(ondes(f) && ondes(f)->isExpanded());
            QVERIFY(f.ouvrir(d("Optique/Lentilles.pdf"))->doubleVue());
            Fenetre *g = f.ouvrirCoffre(b); // depuis le menu « Coffre »
            QVERIFY(g != &f);
            QCOMPARE(g->nbOnglets(), 1);
            QVERIFY(!g->arborescence()->isVisible());
            // Reprendre à zéro un coffre ouvert : ses onglets se ferment.
            QCOMPARE(f.ouvrirCoffre(b, true), g);
            QCOMPARE(g->nbOnglets(), 0);
            QVERIFY(g->arborescence()->isVisible());
            QCOMPARE(f.nbOnglets(), 2);
            QVERIFY(f.messages.isEmpty());
            QApplication::closeAllWindows();
        }
        {
            FenetreTest f;
            lancer(f);
            menu(carte(f, "Optique"), "Reprendre à zéro");
            QCOMPARE(f.coffre().id, a.id);
            QCOMPARE(f.nbOnglets(), 0);
            QTRY_VERIFY(ondes(f));
            QVERIFY(!ondes(f)->isExpanded());
            auto *o = f.ouvrir(d("Optique/Ondes/Huygens.pdf")); // la page lue n'est pas oubliée
            QTRY_VERIFY(o->estCharge());
            QCOMPARE(o->position().page, 3);
            f.close();
        }
        {
            FenetreTest f;
            lancer(f);
            clic(f, "Optique");
            QCOMPARE(f.nbOnglets(), 1);
            f.close();
        }
    }

    void etatDUnCoffreAbime()
    {
        pdf("Optique/passager.pdf");
        const Coffre a = coffre("Optique", {d("Optique")});
        // Séance d'une version précédente, sans état par coffre, avec l'arborescence masquée.
        Session::ecrire({{a.id, {d("Optique/passager.pdf"), d("Optique/Lentilles.pdf")}, 0, {}, {}, {}, false}});
        Session::oublier(a.id);
        QVERIFY(!Reglages::lire("session.json")[u"coffres"].toObject().contains(a.id));
        QVERIFY(QFile::remove(d("Optique/passager.pdf")));
        {
            FenetreTest f;
            f.show();
            f.ouvrirCoffre(a);
            QCOMPARE(f.nbOnglets(), 1);
            QCOMPARE(f.messages.size(), 1);
            QVERIFY(f.messages[0].contains("passager.pdf"));
            f.close();
        }
        // Un PDF déjà ouvert sans coffre reste là, sans doublon.
        {
            FenetreTest f;
            f.show();
            f.ouvrir(d("Radar/SAR.pdf"));
            f.ouvrir(d("Optique/Lentilles.pdf"));
            f.ouvrir(d("Radar/SAR.pdf"));
            f.ouvrirCoffre(a);
            QCOMPARE(f.nbOnglets(), 2);
            QCOMPARE(f.courant()->chemin(), d("Optique/Lentilles.pdf")); // celui du coffre
            QVERIFY(f.messages.isEmpty());
            QVERIFY(!f.arborescence()->isVisible());
            f.ouvrirCoffre(a, true); // plus rien d'ouvert : l'arborescence est montrée
            QCOMPARE(f.nbOnglets(), 0);
            QVERIFY(f.arborescence()->isVisible());
            f.retirerCoffre();
        }
        QVERIFY(!Reglages::lire("session.json")[u"coffres"].toObject().contains(a.id)); // retiré : oublié
    }

    void reprendreCeQuiReste()
    {
        const Coffre a = coffre("Optique", {d("Optique")}), b = coffre("Retiré", {d("Radar")});
        pdf("Optique/passager.pdf");
        Session::ecrire({{a.id, {d("Optique/passager.pdf"), d("Optique/Lentilles.pdf")}, 0, {}, {}, {}, true},
                         {b.id, {d("Radar/SAR.pdf")}, 0, {}, {}, {}, true},
                         {"inconnu", {d("Radar/disparu.pdf")}, 0, {}, {}, {}, true}});
        QVERIFY(QFile::remove(d("Optique/passager.pdf")));
        Coffres::retirer(b.id);
        Seance::instance().demarrer();
        FenetreTest f;
        f.show();
        f.reprendre();
        QCOMPARE(fenetres().size(), 2);
        QCOMPARE(f.coffre().nom, QString("Optique"));
        QCOMPARE(f.nbOnglets(), 1);
        QCOMPARE(f.courant()->chemin(), d("Optique/Lentilles.pdf"));
        QVERIFY(fenetre("")->nbOnglets() == 1); // coffre retiré : ses PDF, sans coffre
        QCOMPARE(f.messages.size(), 1);
        QVERIFY(f.messages[0].contains("passager.pdf") && f.messages[0].contains("disparu.pdf"));
        QApplication::closeAllWindows();
    }

    void seanceEnregistree()
    {
        const Coffre a = coffre("Optique", {d("Optique")}), b = coffre("Radar", {d("Radar")});
        const auto coffres = [] {
            QStringList r;
            for (const auto &e : Session::lire())
                r << (e.coffre.isEmpty() ? QString("-") : Coffres::trouver(e.coffre)->nom);
            r.sort();
            return r;
        };
        {
            // Deux fenêtres fermées à la suite : une même séance.
            FenetreTest f, g;
            f.show();
            g.show();
            f.definirCoffre(a);
            g.definirCoffre(b);
            f.close();
            g.close();
            QCOMPARE(coffres(), (QStringList{"Optique", "Radar"}));
        }
        Seance::instance().demarrer();
        {
            // L'accueil ouvert puis fermé ne change rien.
            FenetreTest f;
            f.show();
            f.close();
            QCOMPARE(coffres(), (QStringList{"Optique", "Radar"}));
            // Un PDF ouvert depuis le gestionnaire de fichiers non plus.
            f.show();
            f.ouvrir(d("Radar/SAR.pdf"));
            f.close();
            QCOMPARE(coffres(), (QStringList{"Optique", "Radar"}));
        }
        Seance::instance().demarrer();
        {
            // Enregistré aussi en cours de route, en cas d'arrêt brutal.
            FenetreTest f;
            f.show();
            f.definirCoffre(b);
            f.ouvrir(d("Radar/SAR.pdf"));
            QTRY_COMPARE(coffres(), QStringList{"Radar"});
            QCOMPARE(Session::lire()[0].onglets, QStringList{d("Radar/SAR.pdf")});
            f.close();
            f.show();
            f.definirCoffre(b); // rouvert aussitôt : compté une fois
            Seance::instance().enregistrer();
            QCOMPARE(coffres(), QStringList{"Radar"});
        }
    }

    void instanceUnique()
    {
        // Le vrai programme, sans écran.
        const auto lancer = [](QProcess &p, const QStringList &args) {
            p.setProcessChannelMode(QProcess::MergedChannels);
            p.start(PROGRAMME, args);
            return p.waitForStarted();
        };
        const auto lus = [] {
            QStringList r;
            for (const auto &x : Lecture::recents())
                r << QFileInfo(x.first).completeBaseName();
            r.sort();
            return r;
        };
        QProcess un, deux, trois, quatre;
        QVERIFY(lancer(un, {d("Radar/SAR.pdf")}));
        QTRY_COMPARE_WITH_TIMEOUT(lus(), QStringList{"SAR"}, 8000);
        QVERIFY(lancer(deux, {d("Radar/Phase.pdf")}));
        QVERIFY(deux.waitForFinished(5000)); // a transmis sa demande
        QCOMPARE(deux.exitCode(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(lus(), (QStringList{"Phase", "SAR"}), 8000);
        QCOMPARE(un.state(), QProcess::Running);
        // Arrêt brutal : le lancement suivant prend la place.
        un.kill();
        QVERIFY(un.waitForFinished());
        QVERIFY(lancer(trois, {d("Radar/Bandes.pdf")}));
        QTRY_COMPARE_WITH_TIMEOUT(lus(), (QStringList{"Bandes", "Phase", "SAR"}), 8000);
        QVERIFY(lancer(quatre, {})); // l'accueil, dans le même programme
        QVERIFY(quatre.waitForFinished(5000));
        QCOMPARE(trois.state(), QProcess::Running);
        trois.kill();
        trois.waitForFinished();
    }

    void rienNEstEcritDansLesLivres()
    {
        const auto etat = [this] {
            QStringList l;
            QDirIterator i(m_dir.path() + "/livres", QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (i.hasNext()) {
                const QFileInfo f(i.next());
                l << QString("%1 %2 %3").arg(f.filePath()).arg(f.size()).arg(f.lastModified().toMSecsSinceEpoch());
            }
            l.sort();
            return l;
        };
        const QStringList avant = etat();
        coffre("Tout", {d("Radar"), d("Optique")});
        lu(d("Radar/SAR.pdf"), 1);
        {
            FenetreTest f;
            f.show();
            QTRY_COMPARE(f.accueil()->recents()[0]->nbImages(), 1);
            QTest::mouseClick(f.accueil()->coffres()[0], Qt::LeftButton);
            f.ouvrir(d("Radar/Phase.pdf"));
            QTRY_VERIFY(f.courant()->estCharge());
            f.close();
        }
        QCOMPARE(etat(), avant);
        QCOMPARE(QDir(m_dir.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), (QStringList{"config", "livres"}));
        QCOMPARE(QDir(m_dir.path() + "/config").entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{"pdfCoffre"});
    }
};

QTEST_MAIN(TestAccueil)
#include "test_accueil.moc"
