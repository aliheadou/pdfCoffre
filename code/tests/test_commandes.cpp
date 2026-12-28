#include "interface/Accueil.h"
#include "interface/Aide.h"
#include "interface/Fenetre.h"
#include "interface/Fiches.h"
#include "interface/Onglets.h"
#include "interface/Proprietes.h"
#include "interface/Seance.h"
#include "interface/Sortie.h"
#include "interface/Theme.h"
#include "pdf/PdfExtrait.h"
#include "pdf/Vignettes.h"
#include "reglages/Fichier.h"
#include "reglages/Lecture.h"
#include "reglages/Session.h"
#include <QClipboard>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPageRanges>
#include <QPrintEngine>
#include <QPrinter>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QtTest>
#include <poppler-qt6.h>

class FenetreTest : public Fenetre
{
public:
    QStringList messages, adresses, questions;
    QString cible; // de la copie
    bool reponse = true;
    std::optional<bool> effacement;
    std::function<void(QPrinter &)> regler; // nulle : renoncer

protected:
    void prevenir(const QString &t) override { messages << t; }
    void ouvrirAdresse(const QString &a) override { adresses << a; }
    bool confirmer(const QString &t, const QString &) override
    {
        questions << t;
        return reponse;
    }
    QString demanderCopie(const QString &nom) override { return cible.endsWith(u'/') ? cible + nom : cible; }
    bool choisirImpression(QPrinter &p, int) override
    {
        if (regler)
            regler(p);
        return bool(regler);
    }
    std::optional<bool> demanderEffacement() override { return effacement; }
};

// Enregistrer une copie, imprimer, propriétés, tout sélectionner, rouvrir un
// onglet, effacer l'historique, et le menu « Aide ».
class TestCommandes : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
public:
    ~TestCommandes() override { delete &Fiches::instance(); } // avant d'effacer m_dir, où il écrit

private:
    QString d(const QString &nom) const { return m_dir.path() + u'/' + nom; }
    QString modele(const QString &nom, const QString &copie = {}) const
    {
        const QString c = d(copie.isEmpty() ? nom : copie);
        QDir().mkpath(QFileInfo(c).path());
        QFile::remove(c);
        QFile::copy(QStringLiteral(DONNEES "/") + nom, c);
        return c;
    }
    QString markdown(const QString &nom, const QByteArray &texte) const
    {
        QFile f(d(nom));
        if (!f.open(QIODevice::WriteOnly) || f.write(texte) != texte.size())
            qFatal("fichier non écrit");
        return f.fileName();
    }
    static QByteArray octets(const QString &chemin)
    {
        QFile f(chemin);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    // Texte de chaque page d'un PDF, sur une ligne ; vide s'il est illisible.
    static QStringList pages(const QByteArray &pdf)
    {
        QStringList r;
        const auto doc = Poppler::Document::loadFromData(pdf);
        for (int i = 0; doc && !doc->isLocked() && i < doc->numPages(); ++i)
            r << doc->page(i)->text({}).simplified();
        return r;
    }
    static void montrer(Fenetre &f)
    {
        f.resize(1100, 750);
        f.show();
        f.activateWindow();
        if (!QTest::qWaitForWindowActive(&f))
            qFatal("fenêtre inactive");
    }
    static Onglet *lu(Fenetre &f, const QString &chemin)
    {
        auto *o = f.ouvrirFichier(chemin);
        if (!QTest::qWaitFor([&] { return o->estCharge(); }))
            qFatal("fichier non lu");
        return o;
    }
    static OngletPdf *pdf(Fenetre &f, const QString &chemin) { return static_cast<OngletPdf *>(lu(f, chemin)); }
    static std::function<void(QPrinter &)> versFichier(const QString &chemin, const QString &choix = {})
    {
        return [=](QPrinter &p) {
            p.setOutputFormat(QPrinter::PdfFormat);
            p.setOutputFileName(chemin);
            if (!choix.isEmpty())
                p.setPageRanges(QPageRanges::fromString(choix));
        };
    }
    static QStringList noms(const Fenetre &f)
    {
        QStringList r;
        for (auto *c : f.findChildren<Onglets *>())
            for (int i = 0; i < c->count(); ++i)
                r << QFileInfo(static_cast<Onglet *>(c->widget(i))->chemin()).completeBaseName();
        return r;
    }
    static QDialog *dialogue(const QString &titre)
    {
        for (QWidget *w : QApplication::topLevelWidgets())
            if (w->isVisible() && w->windowTitle() == titre)
                return qobject_cast<QDialog *>(w);
        return nullptr;
    }

private slots:
    void initTestCase()
    {
        qputenv("XDG_CONFIG_HOME", d("reglages").toLocal8Bit());
        Theme::instance().demarrer();
    }

    // --- Tout sélectionner ---

    void toutSelectionnerPdf()
    {
        FenetreTest f;
        montrer(f);
        auto *o = pdf(f, modele("principal.pdf"));
        QTest::keyClick(&f, Qt::Key_A, Qt::ControlModifier);
        QVERIFY(o->aSelection());
        QApplication::clipboard()->setText("avant");
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_C, Qt::ControlModifier);
        QTRY_VERIFY(QApplication::clipboard()->text() != "avant");
        const QString t = QApplication::clipboard()->text();
        const QStringList attendu = pages(octets(o->chemin()));
        QCOMPARE(attendu.size(), 5);
        const auto serre = [](QString s) { return s.remove(QRegularExpression("\\s+")); };
        QCOMPARE(serre(t), serre(attendu.join(QString()))); // toutes les pages, même jamais affichées
        QTest::mouseClick(o->vue()->viewport(), Qt::LeftButton, {}, {5, 5});
        QVERIFY(!o->aSelection());

        // Dans un champ, Ctrl+A ne choisit que son texte.
        o->ouvrirRecherche();
        QTest::keyClicks(QApplication::focusWidget(), "mot");
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_A, Qt::ControlModifier);
        auto *champ = qobject_cast<QLineEdit *>(QApplication::focusWidget());
        QVERIFY(champ);
        QCOMPARE(champ->selectedText(), QString("mot"));
        QVERIFY(!o->aSelection());
    }

    void toutSelectionnerMarkdown()
    {
        FenetreTest f;
        montrer(f);
        auto *o = lu(f, markdown("note.md", "# Titre\n\nUn mot.\n"));
        QTest::keyClick(&f, Qt::Key_A, Qt::ControlModifier);
        QVERIFY(o->aSelection());
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QApplication::clipboard()->text(), QString("Titre\nUn mot."));
    }

    // Un long document est copié peu à peu, et la barre du haut dit où l'on en est.
    void longueCopie()
    {
        QVector<int> choix;
        for (int i = 0; i < 300; ++i)
            choix << i % 5;
        const auto long300 = PdfExtrait::extraire(modele("principal.pdf"), {}, choix);
        QVERIFY(long300);
        QFile g(d("long.pdf"));
        QVERIFY(g.open(QIODevice::WriteOnly) && g.write(*long300) > 0);
        g.close();
        FenetreTest f;
        montrer(f);
        auto *o = pdf(f, g.fileName());
        QCOMPARE(o->vue()->infos().nbPages(), 300);
        QSignalSpy avance(o->vue(), &PdfVue::copieAvance);
        QApplication::clipboard()->setText("avant");
        o->toutSelectionner();
        o->vue()->copier();
        QCOMPARE(QApplication::clipboard()->text(), QString("avant")); // seulement une fois complet
        QVERIFY(o->findChild<QLabel *>("fil")->text().contains("copie du texte"));
        QTRY_VERIFY_WITH_TIMEOUT(QApplication::clipboard()->text() != "avant", 30000);
        QCOMPARE(QApplication::clipboard()->text().count("Texte liminaire"), 60);
        QVERIFY(avance.size() > 200);
        QCOMPARE(avance.last().at(1).toInt(), 0);
        QVERIFY(!o->findChild<QLabel *>("fil")->text().contains("copie du texte"));
        // Un clic l'arrête : le presse-papiers ne change plus.
        QApplication::clipboard()->setText("avant");
        o->toutSelectionner();
        o->vue()->copier();
        QTest::mouseClick(o->vue()->viewport(), Qt::LeftButton, {}, {5, 5});
        QTest::qWait(200);
        QCOMPARE(QApplication::clipboard()->text(), QString("avant"));
    }

    // --- Enregistrer une copie ---

    void copie()
    {
        const QString origine = modele("principal.pdf");
        const QByteArray contenu = octets(origine);
        const QDateTime date = QFileInfo(origine).lastModified();
        QDir().mkpath(d("ailleurs"));
        FenetreTest f;
        montrer(f);
        lu(f, origine);
        QTest::keyClick(&f, Qt::Key_S, Qt::ControlModifier); // renonce
        f.cible = d("ailleurs/");
        QTest::keyClick(&f, Qt::Key_S, Qt::ControlModifier);
        QTRY_COMPARE(octets(d("ailleurs/principal.pdf")), contenu);

        // Sans extension : la bonne est ajoutée ; un fichier déjà là n'est pas remplacé sans le demander.
        f.cible = d("ailleurs/autre");
        f.enregistrerCopie();
        QTRY_COMPARE(octets(d("ailleurs/autre.pdf")), contenu);
        QVERIFY(f.questions.isEmpty());
        markdown("ailleurs/deja.pdf", "ancien");
        f.cible = d("ailleurs/deja");
        f.reponse = false;
        f.enregistrerCopie();
        QCOMPARE(f.questions.size(), 1);
        QThreadPool::globalInstance()->waitForDone();
        QCOMPARE(octets(d("ailleurs/deja.pdf")), QByteArray("ancien"));

        // Jamais par-dessus l'original, même par un autre chemin.
        QVERIFY(QFile::link(origine, d("ailleurs/lien.pdf")));
        for (const QString &c : {origine, d("ailleurs/../principal.pdf"), d("ailleurs/lien.pdf")}) {
            f.messages.clear();
            f.cible = c;
            f.enregistrerCopie();
            QCOMPARE(f.messages.size(), 1);
        }
        QThreadPool::globalInstance()->waitForDone();
        QCOMPARE(octets(origine), contenu);
        QCOMPARE(QFileInfo(origine).lastModified(), date);

        f.messages.clear();
        f.cible = d("absent/copie.pdf");
        f.enregistrerCopie();
        QTRY_COMPARE(f.messages.size(), 1);
    }

    // --- Imprimer ---

    void imprimerUnPdf()
    {
        const QString origine = modele("principal.pdf"), sortie = d("sortie.pdf");
        const QByteArray contenu = octets(origine);
        const QStringList attendu = pages(contenu);
        FenetreTest f;
        montrer(f);
        auto *o = pdf(f, origine);
        QTest::keyClick(&f, Qt::Key_P, Qt::ControlModifier); // renonce
        QVERIFY(f.messages.isEmpty());
        f.regler = versFichier(sortie);
        QTest::keyClick(&f, Qt::Key_P, Qt::ControlModifier);
        QTRY_COMPARE(octets(sortie), contenu); // tel quel
        f.regler = versFichier(sortie, "2-3,5");
        f.imprimer();
        QTRY_COMPARE(pages(octets(sortie)), (QStringList{attendu[1], attendu[2], attendu[4]}));
        o->allerA({3, 0});
        f.regler = [&](QPrinter &p) {
            versFichier(sortie)(p);
            p.setPrintRange(QPrinter::CurrentPage);
        };
        f.imprimer();
        QTRY_COMPARE(pages(octets(sortie)), QStringList{attendu[3]});
        f.regler = [&](QPrinter &p) { // comme la boîte « Imprimer », de la première à la dernière page choisie
            versFichier(sortie)(p);
            p.setPrintRange(QPrinter::PageRange);
            p.setFromTo(4, 5);
            p.setPageOrder(QPrinter::LastPageFirst);
        };
        f.imprimer();
        QTRY_COMPARE(pages(octets(sortie)), (QStringList{attendu[4], attendu[3]}));

        f.regler = versFichier(sortie, "40-50");
        f.imprimer();
        QCOMPARE(f.messages.size(), 1);
        f.regler = versFichier(origine, "1");
        f.imprimer();
        QCOMPARE(f.messages.size(), 2);
        QThreadPool::globalInstance()->waitForDone();
        QCOMPARE(octets(origine), contenu);
    }

    // Avec la vraie boîte de dialogue.
    void boiteImprimer()
    {
        const QString origine = modele("principal.pdf"), sortie = d("boite.pdf");
        Fenetre f;
        montrer(f);
        lu(f, origine);
        QString propose;
        QTimer::singleShot(300, &f, [&] {
            auto *b = QApplication::activeModalWidget();
            if (!b)
                return;
            auto *nom = b->findChild<QLineEdit *>("filename");
            propose = nom->text();
            nom->setText(sortie);
            b->findChild<QRadioButton *>("printRange")->click();
            b->findChild<QSpinBox *>("from")->setValue(2);
            b->findChild<QSpinBox *>("to")->setValue(3);
            b->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });
        // Sans imprimante, comme sur une machine neuve.
        const QByteArray avant = qgetenv("CUPS_SERVER");
        qputenv("CUPS_SERVER", d("aucun").toLocal8Bit());
        f.imprimer();
        qputenv("CUPS_SERVER", avant);
        QVERIFY2(propose.endsWith("/principal.pdf"), qPrintable(propose));
        QTRY_COMPARE(pages(octets(sortie)), pages(octets(origine)).mid(1, 2));
    }

    void imprimerUnPdfProtege()
    {
        FenetreTest f;
        montrer(f);
        auto *o = f.ouvrir(modele("protege.pdf"));
        QTRY_VERIFY(!o->estCharge() && o->findChild<QLineEdit *>());
        const QString secret = QStringLiteral("secret");
        QCOMPARE(PdfExtrait::extraire(o->chemin(), "faux", {}), std::nullopt);
        QVERIFY(PdfExtrait::protege(o->chemin()) && !PdfExtrait::protege(QStringLiteral(DONNEES "/principal.pdf")));
        Sortie::Impression i{o->chemin(), secret, {}, d("clair.pdf"), {}};
        QCOMPARE(Sortie::imprimer(i), QString());
        QVERIFY(!pages(octets(d("clair.pdf"))).isEmpty()); // s'ouvre sans mot de passe
        i.motDePasse = "faux";
        QVERIFY(!Sortie::imprimer(i).isEmpty());
    }

    // Ce que reçoit CUPS, avec une fausse commande lp.
    void envoyerALImprimante()
    {
        QDir().mkpath(d("bin"));
        QFile lp(d("bin/lp"));
        QVERIFY(lp.open(QIODevice::WriteOnly));
        lp.write("#!/bin/sh\nfor a in \"$@\"; do echo \"$a\"; done > \"" + d("arguments").toUtf8() + "\"\ncat > \"" + d("recu.pdf").toUtf8()
                 + "\"\n[ -e \"" + d("refus").toUtf8() + "\" ] && { echo 'pas de papier' >&2; exit 1; }\nexit 0\n");
        lp.close();
        QVERIFY(lp.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const QByteArray avant = qgetenv("PATH");
        qputenv("PATH", d("bin").toLocal8Bit() + ':' + avant);
        const auto recu = [&] { return QString::fromUtf8(octets(d("arguments"))).split(u'\n', Qt::SkipEmptyParts); };

        QPrinter p;
        p.setDocName("Un titre");
        p.setPageSize(QPageSize(QPageSize::A4));
        p.setCopyCount(3);
        p.setCollateCopies(true);
        const QString origine = modele("principal.pdf", "avec espace.pdf");
        auto i = Sortie::preparer(p, origine, {}, {}, 5);
        QCOMPARE(i.cible, QString());
        for (const char *x : {"media=A4", "sides=one-sided", "Collate=True"})
            QVERIFY2(i.arguments.contains(x), x);
        QCOMPARE(i.arguments.mid(2, 4), (QStringList{"-t", "Un titre", "-n", "3"}));
        QCOMPARE(Sortie::imprimer(i), QString());
        QCOMPARE(recu().last(), origine); // le fichier lui-même
        QVERIFY(octets(d("recu.pdf")).isEmpty());

        i = Sortie::preparer(p, origine, {}, {1, 2}, 5);
        QCOMPARE(Sortie::imprimer(i), QString());
        QVERIFY(!recu().contains(origine));
        QCOMPARE(pages(octets(d("recu.pdf"))), pages(octets(origine)).mid(1, 2));

        markdown("refus", "x");
        QVERIFY(Sortie::imprimer(i).contains("pas de papier"));
        qputenv("PATH", d("vide").toLocal8Bit());
        QVERIFY(Sortie::imprimer(i).contains("cups-client"));
        qputenv("PATH", avant);
    }

    void imprimerUnMarkdown()
    {
        QByteArray t = "# Début\n\n> [!note]- Replié\n> Texte caché\n\n";
        for (int i = 0; i < 150; ++i)
            t += "## Titre" + QByteArray::number(i) + "\n\nParagraphe" + QByteArray::number(i) + " avec quelques mots.\n\n";
        t += "| A | B |\n|---|---|\n";
        for (int i = 0; i < 60; ++i)
            t += "| rang" + QByteArray::number(i) + "x | valeur |\n";
        const QString sortie = d("note.pdf");
        Theme::instance().definirInterface(Theme::Sombre);
        FenetreTest f;
        montrer(f);
        auto *o = static_cast<OngletMarkdown *>(lu(f, markdown("long.md", t)));
        const auto position = o->vue()->position();
        f.regler = versFichier(sortie);
        f.imprimer();
        const QByteArray fait = octets(sortie);
        const QStringList l = pages(fait);
        QVERIFY(l.size() > 5);
        const QString tout = l.join(u' ');
        QVERIFY(l.first().startsWith("Début Replié") && !tout.contains("caché"));
        for (int i = 0; i < 150; ++i) { // rien ne manque, et chaque titre est avec sa suite
            const QString titre = QStringLiteral("Titre%1 Paragraphe%1 avec quelques mots.").arg(i);
            QCOMPARE(tout.count(titre), 1);
            QCOMPARE(std::count_if(l.begin(), l.end(), [&](const QString &x) { return x.contains(titre); }), 1);
        }
        for (int i = 0; i < 60; ++i)
            QCOMPARE(tout.count(QStringLiteral("rang%1x valeur").arg(i)), 1);
        // En clair, même si l'interface est sombre ; l'onglet n'a pas bougé.
        const auto doc = Poppler::Document::loadFromData(fait);
        const QImage image = doc->page(1)->renderToImage(40, 40);
        QCOMPARE(image.pixelColor(2, 2), QColor(Qt::white));
        int sombres = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                sombres += image.pixelColor(x, y).lightness() < 100;
        QVERIFY(sombres > 20 && sombres < image.width() * image.height() / 5);
        QCOMPARE(o->vue()->position(), position);
        QCOMPARE(Theme::couleurs().fond, QColor(0x1c1c1c));

        f.regler = versFichier(sortie, "2");
        f.imprimer();
        QCOMPARE(pages(octets(sortie)), QStringList{l[1]});
        f.regler = versFichier(sortie, "900");
        f.imprimer();
        QCOMPARE(f.messages.size(), 1);
        f.regler = versFichier(d("absent/note.pdf"));
        f.imprimer();
        QCOMPARE(f.messages.size(), 2);
        QVERIFY(f.messages[0] != f.messages[1]);
        Theme::instance().definirInterface(Theme::Claire);
    }

    // --- Propriétés ---

    void proprietes()
    {
        QCOMPARE(Proprietes::format({595.276, 841.89}), QString("210 × 297 mm (A4)"));
        QCOMPARE(Proprietes::format({841.89, 595.276}), QString("297 × 210 mm (A4)"));
        QCOMPARE(Proprietes::format({400, 500}), QString("141 × 176 mm"));
        QCOMPARE(Proprietes::date(QDateTime({2026, 3, 2}, {9, 5})), QString("2 mars 2026 à 9:05"));
        FenetreTest f;
        montrer(f);
        lu(f, modele("principal.pdf"));
        QTest::keyClick(&f, Qt::Key_Return, Qt::AltModifier);
        QTRY_VERIFY(dialogue("Propriétés"));
        auto *p = static_cast<Proprietes *>(dialogue("Propriétés"));
        const QStringList l = p->lignes();
        QCOMPARE(l[0], QString("Nom : principal.pdf"));
        QCOMPARE(l[1], "Emplacement : " + m_dir.path());
        for (const char *x : {"Titre : Document principal", "Pages : 5", "Format : 210 × 297 mm (A4)", "Version : PDF 1.5"})
            QVERIFY2(l.contains(QString::fromUtf8(x)), x);
        // Aucun texte n'est coupé.
        for (auto *t : p->findChildren<QLabel *>())
            QVERIFY2(t->height() >= t->heightForWidth(t->width()), qPrintable(t->text()));
        QTRY_COMPARE(QApplication::activeWindow(), p);
        QTest::keyClick(p, Qt::Key_Escape);
        QTRY_VERIFY(!dialogue("Propriétés"));
        f.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&f));

        lu(f, markdown("note.md", "# Titre\n"));
        QTest::keyClick(&f, Qt::Key_Enter, Qt::AltModifier);
        QTRY_VERIFY(dialogue("Propriétés"));
        QVERIFY(static_cast<Proprietes *>(dialogue("Propriétés"))->lignes().contains("Nom : note.md"));
        dialogue("Propriétés")->close();
    }

    // --- Rouvrir un onglet ---

    void rouvrir()
    {
        const QString a = modele("principal.pdf", "a.pdf"), b = modele("principal.pdf", "b.pdf"), c = markdown("c.md", "# C\n");
        FenetreTest f;
        montrer(f);
        lu(f, a);
        auto *o = pdf(f, b);
        lu(f, c);
        o = pdf(f, b);
        o->vue()->definirMode(PdfVue::PageEntiere);
        o->allerA({3, 0});
        QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(noms(f), (QStringList{"a", "c"}));
        QTest::keyClick(&f, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(noms(f), (QStringList{"a", "b", "c"})); // à sa place
        o = f.courant();
        QVERIFY(o);
        QTRY_VERIFY(o->estCharge());
        QCOMPARE(o->vue()->pageCourante(), 3);
        QCOMPARE(o->vue()->mode(), PdfVue::PageEntiere);

        // Du dernier fermé au premier, jusqu'à la page d'accueil et retour.
        for (int i = 0; i < 3; ++i)
            QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        QVERIFY(f.surAccueil());
        for (int i = 0; i < 4; ++i)
            QTest::keyClick(&f, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(noms(f), (QStringList{"a", "b", "c"}));
        QVERIFY(f.messages.isEmpty());

        // Ouvert à nouveau autrement, il n'est plus à rouvrir ; disparu, c'est dit.
        lu(f, a);
        QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        lu(f, a);
        QTest::keyClick(&f, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(f.nbOnglets(), 3);
        QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        QVERIFY(QFile::remove(a));
        QTest::keyClick(&f, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(f.nbOnglets(), 2);
        QCOMPARE(f.messages.size(), 1);
    }

    void rouvrirDeSonCote()
    {
        const QString a = modele("principal.pdf", "a.pdf"), b = modele("principal.pdf", "b.pdf"), c = modele("principal.pdf", "c.pdf");
        FenetreTest f;
        montrer(f);
        lu(f, a);
        f.mettreEnDeux(true);
        lu(f, b);
        lu(f, c);
        QCOMPARE(f.coteActif(), 1);
        QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier); // c, à droite
        lu(f, b);
        QTest::keyClick(&f, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(f.coteActif(), 1);
        QCOMPARE(f.montre(1)->chemin(), c);
        // Le côté droit se vide : la fenêtre n'est plus scindée.
        QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        QVERIFY(!f.enDeux());
        QTest::keyClick(&f, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(f.nbOnglets(), 2);
        QCOMPARE(f.affiche()->chemin(), b);
    }

    // --- Effacer l'historique ---

    void effacerHistorique()
    {
        const QString a = modele("principal.pdf", "a.pdf"), b = modele("principal.pdf", "b.pdf"), n = markdown("n.md", "# N\n\nTexte\n");
        PositionLecture p;
        p.page = 3;
        p.pages = 5;
        p.vu = QDateTime::currentDateTime().addDays(-1);
        Lecture::ecrire(a, p);
        Lecture::ecrire(b, p);
        PositionMd m;
        m.texte = 1;
        Lecture::ecrireMd(n, m);
        EtatFenetre e;
        e.onglets = QStringList{a};
        QVERIFY(Session::ecrire({e}));
        Seance::instance().demarrer();
        QDir().mkpath(QFileInfo(Vignettes::fichier(a)).path());
        QFile(Vignettes::fichier(a)).open(QIODevice::WriteOnly);

        FenetreTest f;
        montrer(f);
        QCOMPARE(f.accueil()->recents().size(), 2);
        f.effacerHistorique(); // renonce
        QCOMPARE(f.accueil()->recents().size(), 2);
        QVERIFY(QFile::exists(Vignettes::fichier(a)));

        f.effacement = false; // garde les pages lues
        f.effacerHistorique();
        QCOMPARE(f.accueil()->recents().size(), 0);
        QVERIFY(Lecture::recents().isEmpty());
        QVERIFY(Lecture::lire(a, p) && p.page == 3);
        QVERIFY(Seance::instance().precedente().isEmpty() && Session::lire().isEmpty());
        QVERIFY(!QFile::exists(Vignettes::fichier(a)));
        QVERIFY(QFile::exists(a) && QFile::exists(n));

        auto *o = pdf(f, a); // lu de nouveau : à la même page, et dans la liste
        QTRY_COMPARE(o->vue()->pageCourante(), 3);
        QTest::keyClick(&f, Qt::Key_W, Qt::ControlModifier);
        QTRY_COMPARE(f.accueil()->recents().size(), 1);

        f.effacement = true;
        f.effacerHistorique();
        QCOMPARE(f.accueil()->recents().size(), 0);
        QVERIFY(!Lecture::lire(a, p) && !Lecture::lire(b, p) && !Lecture::lireMd(n, m));
        QTest::keyClick(&f, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier); // ni l'onglet fermé
        QCOMPARE(f.nbOnglets(), 0);
    }

    // --- Aide ---

    void priseEnMain()
    {
        FenetreTest f;
        montrer(f);
        QTest::keyClick(&f, Qt::Key_F1);
        QTRY_VERIFY(dialogue("Prise en main"));
        QPointer<QDialog> d = dialogue("Prise en main");
        auto *v = d->findChild<MdVue *>();
        QVERIFY(v && v->toPlainText().startsWith("Prise en main") && v->toPlainText().contains("Les coffres"));
        f.prendreEnMain(); // une seule à la fois
        QCOMPARE(dialogue("Prise en main"), d.data());
        QCOMPARE(f.findChildren<MdVue *>().size(), 1);
        QTRY_COMPARE(QApplication::activeWindow(), d.data());
        QTest::keyClick(d.data(), Qt::Key_Escape);
        QTRY_VERIFY(!d);
    }

    void aPropos()
    {
        QCoreApplication::setApplicationVersion("9.8.7");
        FenetreTest f;
        montrer(f);
        const auto declencher = [&](const QString &texte) {
            for (auto *a : f.findChildren<QAction *>())
                if (a->text() == texte)
                    a->trigger();
        };
        declencher("Signaler un problème");
        QCOMPARE(f.adresses, QStringList{Aide::PROBLEMES});
        declencher("À propos de pdfCoffre");
        auto *d = dialogue("À propos de pdfCoffre");
        QVERIFY(d);
        const auto l = d->findChildren<QLabel *>();
        const auto texte = std::find_if(l.begin(), l.end(), [](const QLabel *x) { return x->text().contains("9.8.7"); });
        QVERIFY(texte != l.end());
        for (const char *x : {"GPL version 3", "Qt 6", "Poppler", "qpdf", "MD4C", "MicroTeX"})
            QVERIFY2((*texte)->text().contains(x), x);
        QVERIFY(std::any_of(l.begin(), l.end(), [](const QLabel *x) { return !x->pixmap().isNull(); }));
        emit (*texte)->linkActivated(Aide::SITE);
        QCOMPARE(f.adresses.last(), Aide::SITE);
        d->close();
    }
};

QTEST_MAIN(TestCommandes)
#include "test_commandes.moc"
