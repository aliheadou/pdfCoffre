#include "coffre/Coffre.h"
#include "coffre/Explorateur.h"
#include "interface/Arborescence.h"
#include "interface/ListeArbre.h"
#include "interface/Theme.h"
#include "interface/EditeurCoffre.h"
#include "interface/Fenetre.h"
#include "interface/Fiches.h"
#include "reglages/Fichier.h"
#include "reglages/Lecture.h"
#include <QCryptographicHash>
#include <QDirIterator>
#include <QLineEdit>
#include <QMenu>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTreeWidget>
#include <QtTest>

class FenetreTest : public Fenetre
{
public:
    QStringList messages, dehors;
    QString dossierChoisi;
    std::optional<Coffre> coffreSaisi;
    QStringList questions;
    bool reponse = true;

protected:
    void prevenir(const QString &t) override { messages << t; }
    void ouvrirDehors(const QString &c, bool) override { dehors << c; }
    bool confirmer(const QString &t, const QString &) override
    {
        questions << t;
        return reponse;
    }
    QString choisirDossier(const QString &, const QString &) override { return dossierChoisi; }
    std::optional<Coffre> editerCoffre(const Coffre &) override { return coffreSaisi; }
};

class TestCoffres : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
public:
    ~TestCoffres() override { delete &Fiches::instance(); } // avant d'effacer m_dir, où il écrit

private:
    QString m_livres;

    QString d(const QString &nom) const { return m_livres + "/" + nom; }
    void creer(const QString &nom, const QByteArray &texte = "x") const
    {
        QVERIFY(QDir().mkpath(QFileInfo(d(nom)).path()));
        QFile f(d(nom));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(texte);
    }
    static Coffre coffre(const QString &nom, const QStringList &dossiers)
    {
        Coffre c;
        c.nom = nom;
        c.dossiers = dossiers;
        Coffres::enregistrer(c);
        return c;
    }
    static QByteArray empreinte(const QString &dossier)
    {
        QStringList l;
        QDirIterator i(dossier, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (i.hasNext()) {
            const QFileInfo f(i.next());
            QString s = f.filePath() + QString::number(f.lastModified().toMSecsSinceEpoch()) + QString::number(f.size());
            if (f.isFile()) {
                QFile x(f.filePath());
                (void)x.open(QIODevice::ReadOnly);
                s += QCryptographicHash::hash(x.readAll(), QCryptographicHash::Sha256).toHex();
            }
            l << s;
        }
        l.sort();
        return QCryptographicHash::hash(l.join('\n').toUtf8(), QCryptographicHash::Sha256);
    }
    // Contenu d'un dossier, tel que l'arborescence le reçoit.
    static QStringList lister(const QString &racine, const QString &dossier, bool tout = false, Explorateur::Etat *etat = nullptr)
    {
        Explorateur e;
        QStringList r;
        bool fini = false;
        QObject ici;
        connect(&e, &Explorateur::contenu, &ici, [&](int, const QString &, const QString &, const QVector<Entree> &l, Explorateur::Etat s) {
            if (s == Explorateur::Partiel)
                return;
            for (const auto &x : l)
                r << QFileInfo(x.chemin).fileName();
            if (etat)
                *etat = s;
            fini = true;
        });
        e.lister(1, racine, dossier, tout);
        if (!QTest::qWaitFor([&] { return fini; }))
            qFatal("lecture trop longue");
        r.sort();
        return r;
    }
    static QStringList noms(const QTreeWidgetItem *i)
    {
        QStringList r;
        for (int k = 0; k < i->childCount(); ++k)
            r << i->child(k)->text(0);
        return r;
    }
    static QTreeWidgetItem *enfant(const QTreeWidgetItem *i, const QString &nom)
    {
        for (int k = 0; k < i->childCount(); ++k)
            if (i->child(k)->text(0) == nom)
                return i->child(k);
        return nullptr;
    }
    static void cliquer(QTreeWidgetItem *i)
    {
        auto *a = i->treeWidget();
        a->scrollToItem(i);
        QTest::mouseClick(a->viewport(), Qt::LeftButton, {}, a->visualItemRect(i).center());
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", (m_dir.path() + "/config").toUtf8());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nulle/part");
        Theme::instance().demarrer(); // avec le style de l'application
        m_livres = m_dir.path() + "/mes livres";
        QVERIFY(QDir().mkpath(m_livres));
        // Books : cas courant.
        creer("Books/chapitre 10.pdf");
        creer("Books/chapitre 2.pdf");
        creer("Books/Écologie_été.pdf");
        creer("Books/zebre.epub");
        creer("Books/ancien.djvu");
        creer("Books/notes.md");
        creer("Books/image.png");
        creer("Books/.cache/secret.pdf");
        creer("Books/_catalogue/CATALOGUE.md");
        creer("Books/profond/a/b/c/perdu.pdf");
        creer("Books/sources/figure.png");
        creer("Books/sources/code/x.py");
        // Papers : deux dossiers homonymes.
        creer("SAT/Papers/Chaleur_1996.pdf");
        creer("GEO/Papers/Relief_2012.pdf");
        QVERIFY(QFile::remove(d("Books/chapitre 2.pdf")));
        QVERIFY(QFile::copy(DONNEES "/annexe été à 2.pdf", d("Books/chapitre 2.pdf")));
    }
    void init() { QDir(Reglages::dossier()).removeRecursively(); }

    void enregistrement()
    {
        Coffre a = coffre("Livres & co", {d("Books"), d("SAT/Papers")});
        Coffre b = coffre("Articles", {d("SAT/Papers")}); // même dossier dans deux coffres
        QVERIFY(!a.id.isEmpty() && a.id != b.id);
        b.ouvert = QDateTime::currentDateTime();
        b.tri = Coffre::Recents;
        b.toutAfficher = true;
        QVERIFY(Coffres::enregistrer(b));
        const auto l = Coffres::lister();
        QCOMPARE(l.size(), 2);
        QCOMPARE(l[0].nom, QString("Articles")); // le plus récent d'abord
        QCOMPARE(l[0].tri, Coffre::Recents);
        QVERIFY(l[0].toutAfficher);
        QCOMPARE(l[1].dossiers, a.dossiers);
        QVERIFY(Coffres::retirer(b.id));
        QCOMPARE(Coffres::lister().size(), 1);
        QVERIFY(QFile::exists(d("SAT/Papers/Chaleur_1996.pdf")));
    }

    void reglagesAbimes()
    {
        coffre("A", {d("Books")});
        const QString f = Reglages::dossier() + "/coffres.json";
        QFile x(f);
        QVERIFY(x.open(QIODevice::WriteOnly));
        x.write("{ \"coffres\": [ tronqu");
        x.close();
        QCOMPARE(Coffres::lister().size(), 0);
        coffre("B", {d("Books")});
        QCOMPARE(Coffres::lister().size(), 1);
        QFile copie(f + ".abime"); // l'ancien contenu reste récupérable
        QVERIFY(copie.open(QIODevice::ReadOnly));
        QVERIFY(copie.readAll().contains("tronqu"));
    }

    void nomsEtChevauchements()
    {
        QCOMPARE(Coffres::nomsDistincts({"/a/SAT/Papers", "/a/GEO/Papers", "/a/Books"}),
                 (QStringList{"Papers (SAT)", "Papers (GEO)", "Books"}));
        QCOMPARE(Coffres::nomsDistincts({"/x/1/P/Q", "/x/2/P/Q"}), (QStringList{"Q (1/P)", "Q (2/P)"}));
        QCOMPARE(Coffres::chevauchements({"/a/b", "/a/bc", "/a/c"}).size(), 0);
        QCOMPARE(Coffres::chevauchements({"/a/b/c", "/a/b"}).size(), 1);
    }

    void contenuDesDossiers()
    {
        const QString b = d("Books");
        // Masqués : fichiers et dossiers cachés, autres fichiers, dossier sans aucun document.
        QCOMPARE(lister(b, b), (QStringList{"_catalogue", "ancien.djvu", "chapitre 10.pdf", "chapitre 2.pdf", "notes.md", "profond",
                                            "zebre.epub", QString("Écologie_été.pdf")}));
        // Un dossier qui n'a que des EPUB ou des DjVu est montré.
        creer("Autres/romans/a.epub");
        creer("Autres/cartes/fond/b.djvu");
        creer("Autres/images/c.png");
        QCOMPARE(lister(d("Autres"), d("Autres")), (QStringList{"cartes", "romans"}));
        QVERIFY(QDir(d("Autres")).removeRecursively());
        const auto tout = lister(b, b, true);
        QVERIFY(tout.contains("sources") && tout.contains("image.png"));
        QVERIFY(!tout.contains(".cache"));
        Explorateur::Etat e;
        lister(d("nulle part"), d("nulle part"), false, &e);
        QCOMPARE(e, Explorateur::Introuvable);
    }

    void bouclesDeLiens()
    {
        // a/retour -> a ; a/vers_b -> b ; b/vers_a -> a ; vide/boucle -> vide
        creer("boucles/a/un.pdf");
        creer("boucles/b/deux.pdf");
        QVERIFY(QDir().mkpath(d("boucles/vide")));
        QVERIFY(QFile::link(d("boucles/a"), d("boucles/a/retour")));
        QVERIFY(QFile::link(d("boucles/b"), d("boucles/a/vers_b")));
        QVERIFY(QFile::link(d("boucles/a"), d("boucles/b/vers_a")));
        QVERIFY(QFile::link(d("boucles/vide"), d("boucles/vide/boucle")));
        QVERIFY(QFile::link(d("boucles/disparu.pdf"), d("boucles/a/casse.pdf")));
        const QString r = d("boucles");
        QCOMPARE(lister(r, r), (QStringList{"a", "b"}));
        QCOMPARE(lister(r, r + "/a"), (QStringList{"un.pdf", "vers_b"}));
        QCOMPARE(lister(r, r + "/a/vers_b"), QStringList{"deux.pdf"}); // vers_a refermerait la boucle

        Explorateur e;
        QStringList vus;
        bool fini = false;
        connect(&e, &Explorateur::resultats, this, [&](int, const QVector<Entree> &l, bool f) {
            for (const auto &x : l)
                vus << x.chemin;
            fini = f;
        });
        e.chercher(1, "pdf", {r, r + "/a"}, false, true);
        QTRY_VERIFY(fini);
        vus.sort();
        QCOMPARE(vus, (QStringList{r + "/a/un.pdf", r + "/b/deux.pdf"})); // une seule fois, par le vrai chemin
        QVERIFY(QDir(r).removeRecursively());
    }

    void rechercheDeNoms()
    {
        Explorateur e;
        QMap<int, QStringList> vus;
        QMap<int, bool> fini;
        connect(&e, &Explorateur::resultats, this, [&](int n, const QVector<Entree> &l, bool f) {
            for (const auto &x : l)
                vus[n] << QFileInfo(x.chemin).fileName();
            fini[n] = f;
        });
        const QStringList racines{d("Books"), d("Books/profond"), d("SAT/Papers")};
        // Frappe rapide : seule la dernière recherche compte, et elle est complète.
        e.chercher(1, "c", racines, false, true);
        e.chercher(2, "ch", racines, false, false);
        e.chercher(3, "CHA pdf", racines, false, false);
        QTRY_VERIFY(fini[3]);
        vus[3].sort();
        QCOMPARE(vus[3], (QStringList{"Chaleur_1996.pdf", "chapitre 10.pdf", "chapitre 2.pdf"}));
        e.chercher(4, "ecologie ete", racines, false, false);
        QTRY_VERIFY(fini[4]);
        QCOMPARE(vus[4], QStringList{QString("Écologie_été.pdf")});
        e.chercher(5, "perdu", racines, false, false); // Books et Books/profond se recouvrent
        QTRY_VERIFY(fini[5]);
        QCOMPARE(vus[5].size(), 1);
        e.chercher(6, "secret", racines, true, true); // dossier caché
        QTRY_VERIFY(fini[6]);
        QCOMPARE(vus[6].size(), 0);
    }

    void arborescence()
    {
        FenetreTest f;
        f.resize(1000, 800);
        f.show();
        f.definirCoffre(coffre("Livres", {d("Books"), d("SAT/Papers"), d("GEO/Papers")}));
        auto *a = f.arborescence()->arbre();
        QCOMPARE(a->topLevelItemCount(), 3);
        QCOMPARE(a->topLevelItem(1)->text(0), QString("Papers (SAT)"));
        QCOMPARE(a->topLevelItem(2)->text(0), QString("Papers (GEO)"));
        auto *b = a->topLevelItem(0);
        QVERIFY(!b->isExpanded());
        cliquer(b);
        QVERIFY(b->isExpanded());
        // Dossiers d'abord, ordre naturel, noms sans extension.
        const QStringList attendu{"_catalogue", "profond", "ancien", "chapitre 2", "chapitre 10", QString("Écologie_été"), "notes", "zebre"};
        QTRY_COMPARE(noms(b), attendu);
        QCOMPARE(enfant(b, "chapitre 2")->text(1), QString("PDF"));
        QCOMPARE(enfant(b, "notes")->text(1), QString("MD"));
        QCOMPARE(enfant(b, "ancien")->text(1), QString("DJVU"));

        // Contenu lu au dépliage, niveau par niveau.
        auto *p = enfant(b, "profond");
        QCOMPARE(p->childCount(), 0);
        cliquer(p);
        QTRY_COMPARE(noms(p), QStringList{"a"});

        // Un PDF s'ouvre ici, un EPUB dehors.
        cliquer(enfant(b, "chapitre 2"));
        QCOMPARE(f.nbOnglets(), 1);
        QTRY_VERIFY(f.courant()->estCharge());
        QCOMPARE(a->currentItem()->text(0), QString("chapitre 2"));
        QCOMPARE(f.windowTitle(), QString("chapitre 2 — Livres — pdfCoffre"));
        cliquer(enfant(b, "zebre"));
        QCOMPARE(f.dehors, QStringList{d("Books/zebre.epub")});
        QCOMPARE(f.nbOnglets(), 1);
        cliquer(enfant(b, "notes")); // un markdown aussi, dans son propre onglet
        QCOMPARE(f.nbOnglets(), 2);
        QCOMPARE(f.affiche()->chemin(), d("Books/notes.md"));
        QVERIFY(!f.courant());

        // Relecture : un nouveau fichier apparaît, un fichier supprimé disparaît, « profond » reste déplié.
        creer("Books/nouveau.pdf");
        QVERIFY(QFile::remove(d("Books/image.png")));
        b->setExpanded(false);
        b->setExpanded(true);
        QTRY_VERIFY(enfant(b, "nouveau"));
        QVERIFY(enfant(b, "profond")->isExpanded());
        QVERIFY(QFile::remove(d("Books/nouveau.pdf")));
        b->setExpanded(false);
        b->setExpanded(true);
        QTRY_VERIFY(!enfant(b, "nouveau"));
        creer("Books/image.png");

        f.arborescence()->toutReplier();
        QVERIFY(!b->isExpanded() && !p->isExpanded());
    }

    void triEtToutAfficher()
    {
        FenetreTest f;
        f.resize(1000, 800);
        f.show();
        const Coffre c = coffre("Livres", {d("Books")});
        f.definirCoffre(c);
        auto *b = f.arborescence()->arbre()->topLevelItem(0);
        QVERIFY(b->isExpanded()); // seul dossier : déplié d'office
        QTRY_COMPARE(b->childCount(), 8);
        QMenu *menu = nullptr;
        for (auto *t : f.arborescence()->findChildren<QToolButton *>())
            if (t->toolTip().startsWith("Tri"))
                menu = t->menu();
        QVERIFY(menu);
        const auto action = [&](const QString &debut) {
            for (auto *x : menu->actions())
                if (x->text().startsWith(debut))
                    return x;
            return static_cast<QAction *>(nullptr);
        };
        action("Nom (Z")->trigger();
        QCOMPARE(noms(b).first(), QString("profond")); // les dossiers restent en tête
        QCOMPARE(noms(b).last(), QString("ancien"));
        QFile x(d("Books/chapitre 10.pdf"));
        QVERIFY(x.open(QIODevice::ReadWrite) && x.setFileTime(QDateTime::currentDateTime().addDays(1), QFileDevice::FileModificationTime));
        x.close();
        b->setExpanded(false);
        b->setExpanded(true);
        action("Modifiés")->trigger();
        QTRY_COMPARE(noms(b).value(2), QString("chapitre 10"));
        action("Tout afficher")->trigger();
        QTRY_VERIFY(enfant(b, "sources") && enfant(b, "image"));
        // Mémorisé pour ce coffre.
        QCOMPARE(Coffres::trouver(c.id)->tri, Coffre::Recents);
        QVERIFY(Coffres::trouver(c.id)->toutAfficher);
        action("Tout afficher")->trigger();
        QTRY_VERIFY(!enfant(b, "sources") && !enfant(b, "image"));
    }

    void filtre()
    {
        FenetreTest f;
        f.resize(1000, 800);
        f.show();
        f.definirCoffre(coffre("Livres", {d("Books"), d("SAT/Papers"), d("GEO/Papers")}));
        QVERIFY(QTest::qWaitForWindowActive(&f));
        QTest::keyClick(&f, Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
        auto *champ = qobject_cast<QLineEdit *>(QApplication::focusWidget());
        QVERIFY(champ);
        QTest::keyClicks(champ, "chapitre");
        auto *t = f.arborescence()->trouves();
        QTRY_COMPARE(t->topLevelItemCount(), 2);
        QTRY_VERIFY(t->isVisible());
        QCOMPARE(t->topLevelItem(0)->text(0), QString("chapitre 2"));
        QCOMPARE(t->topLevelItem(0)->data(0, ListeArbre::RoleDetail).toString(), QString("Books"));
        cliquer(t->topLevelItem(0));
        QCOMPARE(f.nbOnglets(), 1);
        champ->setFocus();
        QTest::keyClick(champ, Qt::Key_Escape);
        QVERIFY(champ->text().isEmpty());
        QVERIFY(f.arborescence()->arbre()->isVisible());
        // Une nouvelle recherche relit les dossiers.
        creer("Books/chapitre 3.pdf");
        QTest::keyClicks(champ, "chapitre");
        QTRY_COMPARE(t->topLevelItemCount(), 3);
        QVERIFY(QFile::remove(d("Books/chapitre 3.pdf")));
        champ->setText("relief");
        QTRY_COMPARE(t->topLevelItemCount(), 1);
        QCOMPARE(t->topLevelItem(0)->data(0, ListeArbre::RoleDetail).toString(), QString("Papers (GEO)"));
    }

    void revelerApresFiltre()
    {
        FenetreTest f;
        f.resize(1000, 800);
        f.show();
        f.definirCoffre(coffre("Livres", {d("SAT/Papers"), d("Books")}));
        auto *a = f.arborescence()->arbre();
        auto *t = f.arborescence()->trouves();
        auto *champ = f.arborescence()->findChild<QLineEdit *>();
        champ->setText("perdu"); // Books/profond/a/b/c/perdu.pdf, rien n'étant déplié
        QTRY_COMPARE(t->topLevelItemCount(), 1);
        cliquer(t->topLevelItem(0));
        QCOMPARE(f.nbOnglets(), 1);
        champ->clear(); // la croix
        QTRY_VERIFY(a->currentItem() && a->currentItem()->text(0) == "perdu");
        QVERIFY(a->isVisible());
        QTRY_VERIFY(a->viewport()->rect().contains(a->visualItemRect(a->currentItem())));
        QCOMPARE(a->currentItem()->parent()->text(0), QString("c"));
        QVERIFY(!a->topLevelItem(0)->isExpanded()); // les autres dossiers ne bougent pas

        // Rien de choisi : l'arborescence reste comme elle était.
        f.arborescence()->toutReplier();
        champ->setText("chapitre");
        QTRY_COMPARE(t->topLevelItemCount(), 2);
        champ->clear();
        QTest::qWait(150);
        QVERIFY(!a->topLevelItem(1)->isExpanded());

        // Fichier disparu entre-temps : on s'arrête au dernier dossier, sans insister.
        creer("Books/profond/bref.pdf");
        champ->setText("bref");
        QTRY_COMPARE(t->topLevelItemCount(), 1);
        t->setCurrentItem(t->topLevelItem(0));
        QVERIFY(QFile::remove(d("Books/profond/bref.pdf")));
        champ->clear();
        QTRY_VERIFY(enfant(a->topLevelItem(1), "profond") && enfant(a->topLevelItem(1), "profond")->isExpanded());
        QTest::qWait(150);
        QVERIFY(!a->currentItem() || a->currentItem()->text(0) != "bref");
    }

    void changementsEntreInventaires()
    {
        Inventaire a, b;
        a.documents = {{"/l/x.pdf", {10, 1}}, {"/l/s/y.pdf", {20, 2}}, {"/l/z.pdf", {30, 3}}};
        b.documents = {{"/l/x.pdf", {99, 9}}, {"/l/t/y.pdf", {20, 2}}, {"/l/n.pdf", {30, 3}}};
        b.absents = {"/m"};
        const auto c = Changements::entre(a, b);
        QCOMPARE(c.deplaces.size(), 1); // y : même nom, même taille, même date
        QCOMPARE(c.deplaces[0].second, QString("/l/t/y.pdf"));
        QCOMPARE(c.disparus, QStringList{"/l/z.pdf"});
        QCOMPARE(c.ajoutes, QStringList{"/l/n.pdf"});
        QCOMPARE(c.absents, QStringList{"/m"});
        QVERIFY(Changements::entre(b, b).aucun());
    }

    void actualiser()
    {
        for (const char *n : {"act/Review/x.pdf", "act/Review/y.pdf", "act/reste.pdf"}) {
            creer(n);
            QVERIFY(QFile::remove(d(n)) && QFile::copy(DONNEES "/annexe été à 2.pdf", d(n)));
        }
        FenetreTest f;
        f.resize(1000, 800);
        f.show();
        QVERIFY(QTest::qWaitForWindowActive(&f));
        f.definirCoffre(coffre("Livres", {d("act")}));
        auto *racine = f.arborescence()->arbre()->topLevelItem(0);
        QTRY_VERIFY(enfant(racine, "Review"));
        enfant(racine, "Review")->setExpanded(true);
        QTRY_COMPARE(enfant(racine, "Review")->childCount(), 2);
        auto *reste = f.ouvrir(d("act/reste.pdf"));
        f.ouvrir(d("act/Review/x.pdf"));
        auto *dehors = f.ouvrir(QString(DONNEES "/principal.pdf")); // hors du coffre
        QTRY_VERIFY(dehors->estCharge() && reste->estCharge());

        // Rien n'a changé.
        QTest::keyClick(&f, Qt::Key_F5);
        QTRY_COMPARE(f.messages.size(), 1);
        QVERIFY(f.messages[0].startsWith("Aucun changement"));

        // Un ajout : annoncé, rien n'est fermé.
        creer("act/nouveau.md");
        QTest::keyClick(&f, Qt::Key_F5);
        QTRY_COMPARE(f.messages.size(), 2);
        QVERIFY(f.messages[1].contains("Ajoutés (1)") && f.messages[1].contains("act/nouveau.md"));
        QTRY_VERIFY(enfant(racine, "nouveau"));
        QVERIFY(enfant(racine, "Review")->isExpanded());
        QCOMPARE(f.nbOnglets(), 3);

        // Dossier déplacé avec un PDF ouvert : avertissement, et « Annuler » ne ferme rien.
        // L'arborescence, elle, suit le disque sans attendre.
        QVERIFY(QDir().mkpath(d("act/archives")) && QDir().rename(d("act/Review"), d("act/archives/Review")));
        f.reponse = false;
        QTest::keyClick(&f, Qt::Key_F5);
        QTRY_COMPARE(f.questions.size(), 1);
        QVERIFY(f.questions[0].contains("Déplacés (2)"));
        QVERIFY(f.questions[0].contains("seront fermés (1)"));
        QCOMPARE(f.nbOnglets(), 3);
        QTRY_VERIFY(!enfant(racine, "Review") && enfant(racine, "archives"));
        QCOMPARE(f.nbOnglets(), 3);

        // Accepté : seul le PDF déplacé est fermé.
        f.reponse = true;
        QTest::keyClick(&f, Qt::Key_F5);
        QTRY_COMPARE(f.questions.size(), 2);
        QCOMPARE(f.nbOnglets(), 2);
        QCOMPARE(f.ouvrir(d("act/reste.pdf")), reste);
        QCOMPARE(f.nbOnglets(), 2);
        QTRY_VERIFY(!enfant(racine, "Review") && enfant(racine, "archives"));

        // Dossier du coffre lui-même déplacé : grisé, et son PDF fermé.
        QVERIFY(QDir().rename(d("act"), d("act2")));
        QTest::keyClick(&f, Qt::Key_F5);
        QTRY_COMPARE(f.questions.size(), 3);
        QVERIFY(f.questions[2].contains("Dossiers introuvables (1)"));
        QCOMPARE(f.nbOnglets(), 1);
        QCOMPARE(f.courant(), dehors);
        QTRY_COMPARE(racine->text(1), QString("absent"));
        // Déjà annoncé : plus rien à signaler.
        QTest::keyClick(&f, Qt::Key_F5);
        QTRY_COMPARE(f.messages.size(), 3);
        QVERIFY(f.messages[2].startsWith("Aucun changement"));
        QVERIFY(QDir(d("act2")).removeRecursively());
    }

    void actualiserAussitotOuvert()
    {
        FenetreTest f;
        f.show();
        f.definirCoffre(coffre("Livres", {d("Books")}));
        f.arborescence()->actualiser(); // avant la fin de la première lecture
        f.arborescence()->actualiser();
        QTRY_COMPARE(f.messages.size(), 1);
        f.arborescence()->actualiser();
        f.definirCoffre(coffre("Autre", {d("SAT/Papers")})); // changement de coffre pendant la lecture
        f.arborescence()->actualiser();
        QTRY_COMPARE(f.messages.size(), 2);
        QVERIFY(f.messages[1].contains("Autre"));
    }

    void clicDroit()
    {
        FenetreTest f;
        f.resize(1000, 800);
        f.show();
        f.definirCoffre(coffre("Livres", {d("Books"), d("nulle part")}));
        auto *a = f.arborescence()->arbre();
        a->topLevelItem(0)->setExpanded(true);
        QTRY_VERIFY(enfant(a->topLevelItem(0), "notes"));
        QTRY_COMPARE(a->topLevelItem(1)->text(1), QString("absent"));
        const auto menu = [](QTreeWidgetItem *i) {
            auto *x = i->treeWidget();
            const QPoint p = x->viewport()->mapTo(x->window(), x->visualItemRect(i).center());
            QTest::mousePress(x->window()->windowHandle(), Qt::RightButton, {}, p);
            QTest::mouseRelease(x->window()->windowHandle(), Qt::RightButton, {}, p);
            QTest::qWait(QApplication::doubleClickInterval() + 50);
            QStringList r;
            if (auto *m = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
                for (auto *x : m->actions())
                    if (!x->isSeparator())
                        r << x->text();
                m->close();
            }
            return r;
        };
        QCOMPARE(menu(a->topLevelItem(0)).size(), 3);                                 // dossier du coffre
        QCOMPARE(menu(enfant(a->topLevelItem(0), "profond")).size(), 2);              // sous-dossier
        QCOMPARE(menu(enfant(a->topLevelItem(0), "notes")).first(), QString("Ouvrir")); // fichier
        QVERIFY(menu(a->topLevelItem(1)).first().startsWith("Relocaliser"));          // dossier absent
        f.arborescence()->findChild<QLineEdit *>()->setText("notes");
        QTRY_COMPARE(f.arborescence()->trouves()->topLevelItemCount(), 1);
        QCOMPARE(menu(f.arborescence()->trouves()->topLevelItem(0)).size(), 5);       // résultat du filtre
    }

    void clicSurDossierAbsent()
    {
        creer("ici/x.pdf");
        QVERIFY(QFile::remove(d("ici/x.pdf")) && QFile::copy(DONNEES "/annexe été à 2.pdf", d("ici/x.pdf")));
        FenetreTest f;
        f.resize(1000, 800);
        f.show();
        const Coffre c = coffre("Livres", {d("ici"), d("Books")});
        f.definirCoffre(c);
        auto *a = f.arborescence()->arbre();
        auto *o = f.ouvrir(d("ici/x.pdf"));
        QTRY_VERIFY(o->estCharge());
        o->allerA({1, 0});
        QVERIFY(QDir().rename(d("ici"), d("là-bas")));
        a->topLevelItem(0)->setExpanded(true);
        QTRY_COMPARE(a->topLevelItem(0)->text(1), QString("absent"));
        QVERIFY(o->estCharge() && o->vue()->infos().nbPages() == 3); // le PDF ouvert reste lisible
        // Un simple clic propose de le relocaliser ; l'onglet ouvert suit.
        f.dossierChoisi = d("là-bas");
        cliquer(a->topLevelItem(0));
        QTRY_COMPARE(Coffres::trouver(c.id)->dossiers.first(), d("là-bas"));
        QCOMPARE(o->chemin(), d("là-bas/x.pdf"));
        QCOMPARE(f.ouvrir(d("là-bas/x.pdf")), o); // pas de second onglet
        QCOMPARE(f.nbOnglets(), 1);
        PositionLecture p;
        QVERIFY(Lecture::lire(d("là-bas/x.pdf"), p));
        QCOMPARE(p.page, 1);
        // Dossier revenu à sa place : le clic le retrouve, sans rien demander.
        QVERIFY(QDir().rename(d("là-bas"), d("ailleurs")));
        a->topLevelItem(0)->setExpanded(false);
        a->topLevelItem(0)->setExpanded(true);
        QTRY_COMPARE(a->topLevelItem(0)->text(1), QString("absent"));
        QVERIFY(QDir().rename(d("ailleurs"), d("là-bas")));
        f.dossierChoisi = d("SAT/Papers");
        cliquer(a->topLevelItem(0));
        QTRY_COMPARE(a->topLevelItem(0)->text(1), QString());
        QCOMPARE(Coffres::trouver(c.id)->dossiers.first(), d("là-bas"));
        QVERIFY(QDir(d("là-bas")).removeRecursively());
    }

    void dossierDeplace()
    {
        creer("avant/x.pdf");
        QVERIFY(QFile::remove(d("avant/x.pdf")) && QFile::copy(DONNEES "/annexe été à 2.pdf", d("avant/x.pdf")));
        PositionLecture lue;
        lue.page = 2;
        Lecture::ecrire(d("avant/x.pdf"), lue);
        QVERIFY(QDir().rename(d("avant"), d("après")));
        FenetreTest f;
        f.show();
        const Coffre c = coffre("Livres", {d("avant"), d("Books")});
        f.definirCoffre(c);
        auto *a = f.arborescence()->arbre();
        QTRY_COMPARE(a->topLevelItem(0)->text(1), QString("absent"));
        QVERIFY(a->topLevelItem(0)->data(0, ListeArbre::RoleOpacite).toFloat() < 0.6 && a->topLevelItem(0)->data(0, ListeArbre::RoleOpacite).isValid()); // grisé
        QCOMPARE(a->topLevelItem(1)->text(1), QString());

        f.dossierChoisi = d("Books"); // déjà présent : refusé
        f.relocaliserDossier(d("avant"));
        QCOMPARE(f.messages.size(), 1);
        f.dossierChoisi = d("après");
        f.relocaliserDossier(d("avant"));
        QCOMPARE(Coffres::trouver(c.id)->dossiers, (QStringList{d("après"), d("Books")}));
        QTRY_COMPARE(a->topLevelItem(0)->childCount(), 1);
        QCOMPARE(a->topLevelItem(0)->text(0), QString("après"));
        PositionLecture p; // la page lue suit le dossier
        QVERIFY(Lecture::lire(d("après/x.pdf"), p));
        QCOMPARE(p.page, 2);
        f.retirerDossier(d("après"));
        QCOMPARE(a->topLevelItemCount(), 1);
        QVERIFY(QFile::exists(d("après/x.pdf")));
        QVERIFY(QDir(d("après")).removeRecursively());
    }

    void editeur()
    {
        QString choix;
        EditeurCoffre e({}, [&] { return choix; });
        QVERIFY(!e.valide());
        QVERIFY(e.ajouterDossier(d("Books")));
        QVERIFY(e.valide());
        QCOMPARE(e.resultat().nom, QString("Books")); // proposé d'après le dossier
        QVERIFY(e.avertissement().isEmpty());
        QVERIFY(!e.ajouterDossier(d("Books/../Books/"))); // le même
        QVERIFY(e.avertissement().contains("déjà dans la liste"));
        QVERIFY(e.ajouterDossier(d("Books/profond"))); // averti, mais permis
        QVERIFY(e.avertissement().contains("compris dans"));
        QCOMPARE(e.resultat().dossiers, (QStringList{d("Books"), d("Books/profond")}));
        e.definirNom("  ");
        QVERIFY(!e.valide());
    }

    void uneFenetreParCoffre()
    {
        const Coffre b = coffre("B", {d("SAT/Papers")});
        FenetreTest f;
        f.show();
        f.coffreSaisi = Coffre{};
        f.coffreSaisi->nom = "A";
        f.coffreSaisi->dossiers = {d("Books")};
        f.nouveauCoffre(); // fenêtre sans coffre : ouvert ici
        QCOMPARE(f.coffre().nom, QString("A"));
        QCOMPARE(Coffres::lister().size(), 2);
        Fenetre *g = f.ouvrirCoffre(b);
        QVERIFY(g != &f);
        QCOMPARE(g->coffre().id, b.id);
        QCOMPARE(f.coffre().nom, QString("A"));
        QCOMPARE(f.ouvrirCoffre(b), g); // déjà ouvert : la même fenêtre
        QCOMPARE(g->ouvrirCoffre(f.coffre()), static_cast<Fenetre *>(&f));
        QPointer<Fenetre> p(g);
        g->close();
        QTRY_VERIFY(!p);
        f.retirerCoffre();
        QVERIFY(f.coffre().id.isEmpty());
        QCOMPARE(Coffres::lister().size(), 1);
        QVERIFY(QFile::exists(d("Books/notes.md")));
    }

    void masquerLePanneau()
    {
        FenetreTest f;
        f.show();
        f.definirCoffre(coffre("Livres", {d("Books")}));
        auto *a = f.arborescence();
        QVERIFY(QTest::qWaitForWindowActive(&f));
        QVERIFY(a->isVisible());
        QTest::keyClick(&f, Qt::Key_F8);
        QVERIFY(!a->isVisible());
        QTest::keyClick(&f, Qt::Key_F11);
        QTest::keyClick(&f, Qt::Key_F11);
        QVERIFY(!a->isVisible()); // reste masqué après le plein écran
        QTest::keyClick(&f, Qt::Key_F8);
        QVERIFY(a->isVisible());
        QTest::keyClick(&f, Qt::Key_F11);
        QVERIFY(!a->isVisible());
        QTest::keyClick(&f, Qt::Key_Escape);
        QVERIFY(a->isVisible());
    }

    void rienNEstEcritDansLesCoffres()
    {
        const QByteArray avant = empreinte(m_livres);
        {
            FenetreTest f;
            f.show();
            const Coffre c = coffre("Livres", {d("Books"), d("SAT/Papers")});
            f.definirCoffre(c);
            auto *b = f.arborescence()->arbre()->topLevelItem(0);
            b->setExpanded(true);
            QTRY_VERIFY(enfant(b, "chapitre 2"));
            cliquer(enfant(b, "chapitre 2"));
            QTRY_VERIFY(f.courant()->estCharge());
            QVERIFY(QTest::qWaitForWindowActive(&f));
            f.arborescence()->saisirFiltre(Arborescence::Noms);
            QTest::keyClicks(QApplication::focusWidget(), "pdf");
            QTRY_VERIFY(f.arborescence()->trouves()->topLevelItemCount() > 3);
            f.retirerDossier(d("SAT/Papers"));
            f.retirerCoffre();
        }
        QCOMPARE(empreinte(m_livres), avant);
        QVERIFY(Reglages::dossier().startsWith(m_dir.path()));
    }
};

QTEST_MAIN(TestCoffres)
#include "test_coffres.moc"
