#include "coffre/Textes.h"
#include "interface/Arborescence.h"
#include "interface/Fenetre.h"
#include "interface/ListeArbre.h"
#include "interface/Theme.h"
#include "pdf/PdfTravail.h"
#include "reglages/Fichier.h"
#include <QCryptographicHash>
#include <QDirIterator>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPdfWriter>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTreeWidget>
#include <QtTest>
#include <poppler-qt6.h>
#include <thread>

// Recherche dans le texte des fichiers d'un coffre.
class TestTextes : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QString m_livres;

    static void ecrire(const QString &chemin, const QByteArray &contenu)
    {
        QDir().mkpath(QFileInfo(chemin).path());
        QFile f(chemin);
        if (!f.open(QIODevice::WriteOnly) || f.write(contenu) != contenu.size())
            qFatal("écriture impossible");
    }
    // Une page par texte ; vide : une image, comme une page numérisée.
    static void ecrirePdf(const QString &chemin, const QStringList &pages, int interligne = 16)
    {
        QDir().mkpath(QFileInfo(chemin).path());
        QPdfWriter w(chemin);
        w.setResolution(72);
        QPainter g(&w);
        g.setFont(QFont(QStringLiteral("DejaVu Sans"), 12));
        for (int i = 0; i < pages.size(); ++i) {
            if (i)
                w.newPage();
            if (pages[i].isEmpty())
                g.fillRect(50, 50, 200, 200, Qt::gray);
            int y = 60;
            for (const QString &ligne : pages[i].split(u'\n'))
                g.drawText(40, y += interligne, ligne);
        }
    }
    static QByteArray empreinte(const QString &dossier)
    {
        QStringList l;
        for (QDirIterator i(dossier, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories); i.hasNext();) {
            const QFileInfo f(i.next());
            QFile x(f.filePath());
            l << f.filePath() + QString::number(f.lastModified().toMSecsSinceEpoch())
                     + (f.isFile() && x.open(QIODevice::ReadOnly) ? QCryptographicHash::hash(x.readAll(), QCryptographicHash::Sha256).toHex() : QByteArray());
        }
        l.sort();
        return l.join(u'\n').toUtf8();
    }
    // La réponse une fois tout lu.
    struct Attente {
        ResultatsTextes r;
        int numero = 0, lus = 0, total = -1;
    };
    static ResultatsTextes demander(Textes &t, const QString &texte, bool relire, int *aLire = nullptr)
    {
        static int numero = 100;
        const int n = ++numero;
        auto a = std::make_shared<Attente>();
        QObject ici;
        connect(&t, &Textes::avancement, &ici, [=](int lus, int total) { a->lus = lus, a->total = total; });
        connect(&t, &Textes::resultats, &ici, [=](int num, const ResultatsTextes &r) { a->numero = num, a->r = r; });
        t.chercher(n, texte, relire);
        if (relire && !QTest::qWaitFor([&] { return a->total >= 0 && a->lus == a->total; }, 15000))
            qFatal("lecture trop longue");
        if (aLire)
            *aLire = a->total;
        t.chercher(n, texte, false); // tout est lu
        a->numero = 0;
        if (!QTest::qWaitFor([&] { return a->numero == n; }, 5000))
            qFatal("pas de réponse");
        QTest::qWait(20);
        return a->r;
    }
    static QStringList noms(const ResultatsTextes &r)
    {
        QStringList l;
        for (const auto &f : r.trouves)
            l << f.fichier.nom;
        return l;
    }
    Coffre coffre(const QString &nom)
    {
        Coffre c;
        c.nom = nom;
        c.dossiers = {m_livres};
        Coffres::enregistrer(c);
        return c;
    }
    static void montrer(Fenetre &f)
    {
        f.resize(1200, 800);
        f.show();
        f.activateWindow();
        if (!QTest::qWaitForWindowActive(&f))
            qFatal("fenêtre inactive");
    }
    static QTreeWidgetItem *fichier(QTreeWidget *l, const QString &nom)
    {
        for (int i = 0; i < l->topLevelItemCount(); ++i)
            if (l->topLevelItem(i)->text(0) == nom)
                return l->topLevelItem(i);
        return nullptr;
    }
    static void cliquer(QTreeWidgetItem *i)
    {
        i->treeWidget()->doItemsLayout();
        i->treeWidget()->scrollToItem(i);
        QTest::mouseClick(i->treeWidget()->viewport(), Qt::LeftButton, {}, i->treeWidget()->visualItemRect(i).center());
    }
    static QString extrait(const QTreeWidgetItem *i) { return i->data(0, ListeArbre::RoleExtrait).toString(); }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nulle/part");
        qputenv("XDG_CONFIG_HOME", (m_dir.path() + "/config").toUtf8());
        Theme::instance().demarrer();
        m_livres = m_dir.path() + "/livres";
        ecrirePdf(m_livres + "/Atmosphère.pdf", {"Le transfert radiatif\nde l'atmosphère terrestre.", "Rien d'utile sur cette page-là.", "Transfert\nradiatif, encore : l'épaisseur optique.",
                                                 "La correction atmo-\nsphérique des images."});
        ecrirePdf(m_livres + "/sous/Orbites.pdf", {"Les orbites des satellites, sans aucun transfert."});
        ecrirePdf(m_livres + "/Numérisé.pdf", {"", "", ""});
        ecrire(m_livres + "/Abîmé.pdf", "ceci n'est pas un PDF");
        QVERIFY(QFile::copy(DONNEES "/protege.pdf", m_livres + "/Protégé.pdf"));
        ecrire(m_livres + "/Notes.md", "Une phrase avant les titres.\n\n# Transfert\n\nLe **transfert radiatif** en deux mots.\n\n## Épaisseur\n\n- l'épaisseur *optique*\n");
        ecrire(m_livres + "/Livre.epub", "transfert");
    }
    void init()
    {
        for (const Coffre &c : Coffres::lister())
            Coffres::retirer(c.id);
    }

    void motsDUneRecherche()
    {
        QCOMPARE(BaseTextes::termes("Équation du  transfert"), (QStringList{"equation", "du", "transfert"}));
        QCOMPARE(BaseTextes::termes("« transfert radiatif » ÉTÉ"), (QStringList{"transfert radiatif", "ete"}));
        QCOMPARE(BaseTextes::termes("\"non fermé"), (QStringList{"non ferme"}));
        QCOMPARE(BaseTextes::termes("l'eau, l'eau !"), (QStringList{"l eau"}));
        QVERIFY(BaseTextes::termes(" !? ").isEmpty());
        QVector<int> places;
        const QString t = QStringLiteral("Aﬃx é𝐀z");
        QCOMPARE(BaseTextes::simplifier(t, &places), QString("affix eaz"));
        QCOMPARE(places, (QVector<int>{0, 1, 1, 1, 2, 3, 4, 5, 7}));
        QCOMPARE(BaseTextes::trouver("eau beau eaux", "eau").size(), 2); // pas au milieu d'un mot
        QCOMPARE(BaseTextes::trouver("de des", "de").size(), 1);          // très court : le mot entier
        QCOMPARE(BaseTextes::trouver("transfert - radiatif", "transfert radiatif").size(), 1);
    }

    void gardeLesTextes()
    {
        BaseTextes b;
        QVERIFY(b.ouverte());
        QVERIFY(BaseTextes::chemin().startsWith(m_dir.path()));
        QCOMPARE(QFileInfo(BaseTextes::chemin()).permissions() & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
        const auto pages = [&](const QStringList &termes) {
            int n = 0;
            b.chercher(termes, [&](qint64, int) { return ++n > 0; });
            return n;
        };
        QVERIFY(b.enregistrer("/a.pdf", 10, 20, BaseTextes::Lu, {{0, "i", "Correction atmo-\nsphérique, sous-\nsol"}, {4, "5", "Réflectance de surface"}}));
        QCOMPARE(pages({"atmospherique"}), 1);
        QCOMPARE(pages({"sous sol"}), 1);
        QCOMPARE(pages({"soussol"}), 1);
        QCOMPARE(pages({"reflec"}), 1);
        QCOMPARE(pages({"reflec", "surface"}), 1);
        QCOMPARE(pages({"reflec", "atmospherique"}), 0); // pas sur la même page
        const auto f = b.fichiers().value("/a.pdf");
        QVERIFY(f.taille == 10 && f.modifie == 20 && f.etat == BaseTextes::Lu && !f.aLire(10, 20) && f.aLire(11, 20) && f.aLire(10, 21));
        QCOMPARE(b.page(f.id, 4).texte, QString("Réflectance de surface"));
        QCOMPARE(b.page(f.id, 4).titre, QString("5"));
        QCOMPARE(b.page(f.id, 0).texte, QString("Correction atmosphérique, soussol"));
        // Une nouvelle version remplace l'ancienne.
        QVERIFY(b.enregistrer("/a.pdf", 11, 21, BaseTextes::Lu, {{0, "i", "Autre chose"}}));
        QCOMPARE(pages({"reflec"}), 0);
        QCOMPARE(pages({"autre"}), 1);
        b.retirer({b.fichiers().value("/a.pdf").id});
        QCOMPARE(pages({"autre"}), 0);
        QVERIFY(b.fichiers().isEmpty());
    }

    // Un fichier qui arrête l'application n'est essayé que deux fois ; une nouvelle version, de nouveau.
    void lectureInterrompue()
    {
        BaseTextes b;
        const auto etat = [&] { return b.fichiers().value("/b.pdf"); };
        b.commencer("/b.pdf", 1, 1);
        QVERIFY(etat().aLire(1, 1) && !etat().ecarte());
        b.renoncer("/b.pdf"); // l'utilisateur a fermé la fenêtre
        QVERIFY(etat().aLire(1, 1) && !etat().ecarte());
        b.commencer("/b.pdf", 1, 1);
        b.commencer("/b.pdf", 1, 1);
        QVERIFY(!etat().aLire(1, 1) && etat().ecarte());
        QVERIFY(etat().aLire(1, 2));
        b.commencer("/b.pdf", 1, 2);
        QVERIFY(etat().aLire(1, 2));
        QVERIFY(b.enregistrer("/b.pdf", 1, 2, BaseTextes::Lu, {{0, "1", "texte"}}));
        QVERIFY(!etat().aLire(1, 2) && !etat().ecarte());
        b.retirer({etat().id});
    }

    void baseAbimee()
    {
        { BaseTextes b; QVERIFY(b.enregistrer("/c.pdf", 1, 1, BaseTextes::Lu, {{0, "1", "texte"}})); }
        for (const char *fin : {"-wal", "-shm"})
            QFile::remove(BaseTextes::chemin() + fin);
        ecrire(BaseTextes::chemin(), QByteArray(9000, 'x'));
        BaseTextes b;
        QVERIFY(b.ouverte() && b.fichiers().isEmpty());
        QVERIFY(b.enregistrer("/c.pdf", 1, 1, BaseTextes::Lu, {{0, "1", "texte"}}));
        b.retirer({b.fichiers().value("/c.pdf").id});
    }

    void extraits()
    {
        const QString avant = QString("mot ").repeated(40), apres = QString(" suite").repeated(40);
        const auto trouves = [](const Passage &p) {
            QStringList l;
            for (const auto &[debut, longueur] : p.mots)
                l << p.extrait.mid(debut, longueur);
            return l;
        };
        Passage p = Textes::composer({3, "4", avant + "l'Épaisseur optique" + apres}, {"epaisseur"});
        QVERIFY(p.extrait.startsWith(u'…') && p.extrait.endsWith(u'…') && p.extrait.size() < 160);
        QCOMPARE(trouves(p), QStringList{"Épaisseur"});
        QVERIFY(p.mots.first().first < 40);
        QVERIFY(p.page == 3 && p.titre == "4");
        // Autour de l'endroit qui réunit tous les mots ; l'expression, si elle y est.
        p = Textes::composer({0, "1", "optique" + apres + " épaisseur et optique"}, {"epaisseur", "optique"});
        QCOMPARE(trouves(p), (QStringList{"épaisseur", "optique"}));
        QCOMPARE(p.termes, (QStringList{"epaisseur", "optique"}));
        p = Textes::composer({0, "1", "optique" + apres + " épaisseur optique"}, {"epaisseur", "optique"});
        QCOMPARE(trouves(p), QStringList{"épaisseur optique"});
        QCOMPARE(p.termes, QStringList{"epaisseur optique"});
        // Le titre d'une partie n'est pas répété.
        p = Textes::composer({2, "Épaisseur", "Épaisseur l'épaisseur optique"}, {"epaisseur"});
        QCOMPARE(p.extrait, QString("l'épaisseur optique"));
        QCOMPARE(trouves(p), QStringList{"épaisseur"});
        QVERIFY(Textes::composer({2, "Épaisseur", "Épaisseur"}, {"epaisseur"}).extrait.isEmpty());
    }

    void litLesFichiers()
    {
        const std::atomic_bool stop{false};
        QVector<BaseTextes::Page> p;
        QCOMPARE(Textes::lire(m_livres + "/Atmosphère.pdf", p, stop), BaseTextes::Lu);
        QCOMPARE(p.size(), 4);
        QVERIFY(p[0].texte.contains("transfert radiatif\nde l'atmosphère"));
        QCOMPARE(p[3].titre, QString("4"));
        p.clear();
        QCOMPARE(Textes::lire(m_livres + "/Numérisé.pdf", p, stop), BaseTextes::SansTexte);
        p.clear();
        QCOMPARE(Textes::lire(m_livres + "/Protégé.pdf", p, stop), BaseTextes::Protege);
        QCOMPARE(Textes::lire(m_livres + "/Abîmé.pdf", p, stop), BaseTextes::Illisible);
        QCOMPARE(Textes::lire(m_livres + "/absent.pdf", p, stop), BaseTextes::Illisible);
        QVERIFY(p.isEmpty());
        QCOMPARE(Textes::lire(m_livres + "/Notes.md", p, stop), BaseTextes::Lu);
        QStringList titres;
        for (const auto &x : p)
            titres << x.titre;
        QCOMPARE(titres, (QStringList{"", "Transfert", "Épaisseur"}));
        QVERIFY(p[1].texte.contains("transfert radiatif en deux mots") && !p[1].texte.contains(u'*'));
        QVERIFY(p[2].numero > p[1].numero);
        p.clear();
        QCOMPARE(Textes::lire(DONNEES "/principal.pdf", p, stop), BaseTextes::Lu);
        QCOMPARE(p[0].titre, QString("i")); // le numéro imprimé
    }

    void chercheDansLeCoffre()
    {
        coffre("Livres");
        const QByteArray avant = empreinte(m_livres);
        Textes t;
        t.definirRacines({m_livres});
        int aLire = 0;
        ResultatsTextes r = demander(t, "transfert radiatif", true, &aLire);
        QCOMPARE(aLire, 6); // ni l'EPUB
        QCOMPARE(noms(r), (QStringList{"Atmosphère", "Notes"}));
        QVERIFY(r.fichiers == 2 && r.passages == 3 && r.trouves[0].total == 2);
        QCOMPARE(r.trouves[0].passages[1].page, 2);
        QCOMPARE(r.trouves[1].passages[0].titre, QString("Transfert"));
        QStringList ecartes;
        for (const auto &[f, etat] : r.ecartes)
            ecartes << f.nom + QString::number(etat);
        QCOMPARE(ecartes, (QStringList{"Abîmé3", "Numérisé1", "Protégé2"}));
        QCOMPARE(noms(demander(t, "ATMOSPHERIQUE", false)), QStringList{"Atmosphère"});
        QCOMPARE(noms(demander(t, "satel", false)), QStringList{"Orbites"});
        QCOMPARE(noms(demander(t, "radiatif orbites", false)), QStringList());
        QVERIFY(demander(t, "!", false).trouves.isEmpty()); // répond quand même

        // Ensuite, seulement ce qui a changé.
        r = demander(t, "transfert", true, &aLire);
        QCOMPARE(aLire, 0);
        QCOMPARE(empreinte(m_livres), avant); // rien n'a été écrit dans le coffre
        QTest::qWait(20);
        ecrire(m_livres + "/Notes.md", "Une version sans le mot.\n");
        ecrirePdf(m_livres + "/Nouveau.pdf", {"Un autre transfert radiatif."});
        QVERIFY(QFile::rename(m_livres + "/sous/Orbites.pdf", m_dir.path() + "/Orbites.pdf"));
        r = demander(t, "transfert", true, &aLire);
        QCOMPARE(aLire, 2);
        QCOMPARE(noms(r), (QStringList{"Atmosphère", "Nouveau"}));
        QVERIFY(!BaseTextes().fichiers().contains(QFileInfo(m_livres).canonicalFilePath() + "/sous/Orbites.pdf")); // oublié

        // Un dossier absent, comme un disque débranché, garde ses textes.
        const auto connus = BaseTextes().fichiers().size();
        QVERIFY(QDir().rename(m_livres, m_livres + "2"));
        QVERIFY(demander(t, "transfert", true).trouves.isEmpty());
        QVERIFY(QDir().rename(m_livres + "2", m_livres));
        QCOMPARE(BaseTextes().fichiers().size(), connus);
        demander(t, "transfert", true, &aLire);
        QCOMPARE(aLire, 0);

        QVERIFY(QFile::remove(m_livres + "/Nouveau.pdf"));
        QVERIFY(QFile::rename(m_dir.path() + "/Orbites.pdf", m_livres + "/sous/Orbites.pdf"));
        ecrire(m_livres + "/Notes.md", "Une phrase avant les titres.\n\n# Transfert\n\nLe **transfert radiatif** en deux mots.\n\n## Épaisseur\n\n- l'épaisseur *optique*\n");
    }

    // La toute première page du programme, lue par plusieurs fils au même instant.
    void premieresPages()
    {
        PdfTravail::preparerPoppler();
        std::vector<std::unique_ptr<Poppler::Document>> docs;
        for (int i = 0; i < 10; ++i)
            docs.push_back(Poppler::Document::load(DONNEES "/principal.pdf"));
        std::atomic_int prets{0}, lues{0};
        std::vector<std::thread> fils;
        for (const auto &d : docs)
            fils.emplace_back([&, doc = d.get()] {
                const auto p = doc->page(0);
                for (++prets; prets < 10;)
                    ;
                lues += !p->textList().empty() && !p->renderToImage().isNull();
            });
        for (auto &f : fils)
            f.join();
        QCOMPARE(int(lues), 10);
    }

    // Deux fenêtres, et un changement de coffre en pleine lecture.
    void lecturesEnMemeTemps()
    {
        const QString d = m_dir.path() + "/beaucoup";
        for (int i = 0; i < 30; ++i)
            ecrirePdf(d + QStringLiteral("/%1.pdf").arg(i), {"commun numéro" + QString::number(i), "deuxième page"});
        Coffre c;
        c.nom = "Beaucoup";
        c.dossiers = {d};
        Coffres::enregistrer(c);
        Textes a, b;
        a.definirRacines({d});
        b.definirRacines({d});
        b.chercher(1, "commun", true);
        a.chercher(1, "commun", true);
        QTest::qWait(5);
        a.definirRacines({d}); // abandonne, et recommence
        QCOMPARE(demander(a, "commun", true).fichiers, 30);
        QCOMPARE(demander(b, "commun", true).fichiers, 30);
        for (const auto &f : BaseTextes().fichiers())
            QCOMPARE(f.essais, 0);
        QDir(d).removeRecursively();
    }

    void dansLePanneau()
    {
        Fenetre f;
        montrer(f);
        f.definirCoffre(coffre("Livres"));
        auto *a = f.arborescence();
        auto *champ = a->findChild<QLineEdit *>();
        QTest::keyClick(&f, Qt::Key_F, Qt::ControlModifier | Qt::AltModifier);
        QCOMPARE(a->recherche(), Arborescence::DansLesTextes);
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget *>(champ));
        QTest::keyClicks(champ, "transfert radiatif");
        auto *l = a->trouves();
        QTRY_VERIFY(fichier(l, "Atmosphère") && fichier(l, "Notes") && fichier(l, "Fichiers sans texte à fouiller"));
        QTRY_COMPARE(fichier(l, "Fichiers sans texte à fouiller")->childCount(), 3);
        QTreeWidgetItem *livre = fichier(l, "Atmosphère");
        QCOMPARE(livre->childCount(), 2);
        QVERIFY(livre->isExpanded());
        QCOMPARE(livre->child(1)->text(0), QString("p. 3"));
        QVERIFY(extrait(livre->child(1)).contains("Transfert radiatif, encore"));

        // Un clic ouvre le PDF à cette page, et y surligne les mots.
        cliquer(livre->child(1));
        QTRY_VERIFY(f.courant() && f.courant()->estCharge());
        auto *o = qobject_cast<OngletPdf *>(f.courant());
        QVERIFY(o);
        QTRY_COMPARE(o->vue()->pageCourante(), 2);
        QTRY_COMPARE(o->vue()->nbResultats(), 3); // l'expression coupée par un retour à la ligne compte pour deux
        QCOMPARE(o->vue()->resultatCourant(), 2);
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget *>(o->vue()));
        // Déjà ouvert : le même onglet, à l'autre page.
        cliquer(fichier(l, "Atmosphère")->child(0));
        QTRY_COMPARE(o->vue()->pageCourante(), 0);
        QTRY_COMPARE(o->vue()->resultatCourant(), 1);
        QCOMPARE(f.courant(), o);

        // Un markdown, à la partie trouvée.
        cliquer(fichier(l, "Notes")->child(0));
        auto *m = qobject_cast<OngletMarkdown *>(f.affiche());
        QVERIFY(m);
        QTRY_VERIFY(m->estCharge());
        QTRY_VERIFY(m->findChild<MdVue *>()->nbResultats() >= 1);

        // Les mêmes mots, dans les noms de fichiers, puis de nouveau dans les textes.
        QTest::keyClick(&f, Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(a->recherche(), Arborescence::Noms);
        champ->setText("orbites");
        QTRY_VERIFY(l->topLevelItemCount() == 1 && l->topLevelItem(0)->text(0) == "Orbites" && l->topLevelItem(0)->childCount() == 0);
        for (auto *b : a->findChildren<QToolButton *>())
            if (b->text() == "Textes")
                b->click();
        QTRY_VERIFY(fichier(l, "Orbites") && fichier(l, "Orbites")->childCount() == 1);
        champ->setText("!");
        QTRY_VERIFY(!fichier(l, "Orbites"));
        champ->clear();
        QTRY_VERIFY(a->arbre()->isVisible());
        QTest::qWait(100);
        QVERIFY(a->arbre()->isVisible());
    }

    // Une expression que Poppler ne retrouve pas d'une ligne à l'autre : ses mots sont surlignés.
    void lignesEspacees()
    {
        ecrirePdf(m_livres + "/Espacé.pdf", {"Première page.", "Un brouillon rédigé\navec soin."}, 30);
        Fenetre f;
        montrer(f);
        f.definirCoffre(coffre("Livres"));
        f.arborescence()->saisirFiltre(Arborescence::DansLesTextes);
        f.arborescence()->findChild<QLineEdit *>()->setText("rédigé avec");
        auto *l = f.arborescence()->trouves();
        QTRY_VERIFY(fichier(l, "Espacé"));
        cliquer(fichier(l, "Espacé")->child(0));
        QTRY_VERIFY(f.courant() && f.courant()->estCharge());
        auto *v = qobject_cast<OngletPdf *>(f.courant())->vue();
        QTRY_COMPARE(v->nbResultats(), 2);
        QCOMPARE(v->pageCourante(), 1);
        QCOMPARE(v->resultatCourant(), 1);
        QVERIFY(QFile::remove(m_livres + "/Espacé.pdf"));
    }

    void pagesSuivantes()
    {
        QStringList pages;
        for (int i = 1; i <= 30; ++i)
            pages << QStringLiteral("Le mot refrain, page %1.").arg(i);
        ecrirePdf(m_livres + "/Long.pdf", pages);
        Fenetre f;
        montrer(f);
        f.definirCoffre(coffre("Livres"));
        f.arborescence()->saisirFiltre(Arborescence::DansLesTextes);
        f.arborescence()->findChild<QLineEdit *>()->setText("refrain");
        auto *l = f.arborescence()->trouves();
        QTRY_VERIFY(fichier(l, "Long"));
        QCOMPARE(fichier(l, "Long")->childCount(), 4);
        QCOMPARE(fichier(l, "Long")->child(3)->text(0), QString("Montrer d'autres pages (27)"));
        cliquer(fichier(l, "Long")->child(3));
        QTRY_COMPARE(fichier(l, "Long")->childCount(), 24);
        cliquer(fichier(l, "Long")->child(23));
        QTRY_COMPARE(fichier(l, "Long")->childCount(), 30);
        QCOMPARE(fichier(l, "Long")->child(29)->text(0), QString("p. 30"));
        cliquer(fichier(l, "Long")->child(29));
        QTRY_VERIFY(f.courant() && f.courant()->estCharge());
        QTRY_COMPARE(qobject_cast<OngletPdf *>(f.courant())->vue()->pageCourante(), 29);
        QVERIFY(QFile::remove(m_livres + "/Long.pdf"));
    }

    // Clic droit sur un passage : ouvrir de l'autre côté, à cette page.
    void deLAutreCote()
    {
        Fenetre f;
        montrer(f);
        f.definirCoffre(coffre("Livres"));
        f.arborescence()->saisirFiltre(Arborescence::DansLesTextes);
        f.arborescence()->findChild<QLineEdit *>()->setText("épaisseur");
        auto *l = f.arborescence()->trouves();
        QTRY_VERIFY(fichier(l, "Atmosphère") && fichier(l, "Notes"));
        cliquer(fichier(l, "Notes")->child(0));
        QTRY_VERIFY(f.affiche() && f.affiche()->estCharge());
        auto *i = fichier(l, "Atmosphère")->child(0);
        const QPoint p = l->visualItemRect(i).center();
        QTimer::singleShot(50, this, [&] {
            auto *m = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QAction *choix = nullptr;
            for (auto *x : m ? m->actions() : QList<QAction *>())
                if (x->text() == "Ouvrir à côté")
                    choix = x;
            if (choix)
                QTest::mouseClick(m, Qt::LeftButton, {}, m->actionGeometry(choix).center());
            else if (m)
                m->close();
        });
        QContextMenuEvent e(QContextMenuEvent::Mouse, p, l->viewport()->mapToGlobal(p));
        QApplication::sendEvent(l->viewport(), &e);
        QTRY_VERIFY(f.montre(0) && f.montre(1));
        auto *o = qobject_cast<OngletPdf *>(f.montre(1));
        QVERIFY(o);
        QTRY_VERIFY(o->estCharge());
        QTRY_COMPARE(o->vue()->pageCourante(), 2);
        QTRY_COMPARE(o->vue()->nbResultats(), 1);
    }
};

QTEST_MAIN(TestTextes)
#include "test_textes.moc"
