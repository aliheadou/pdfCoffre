#include "interface/Theme.h"
#include "markdown/DocumentMd.h"
#include "markdown/Equation.h"
#include "markdown/MdVue.h"
#include <QAbstractTextDocumentLayout>
#include <QClipboard>
#include <QPainter>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QtTest>
#include <cmath>
#include <functional>

using namespace Markdown;

class TestEquations : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

    static std::shared_ptr<const Equation> lire(const char *code, bool centree = false, double taille = 40, double largeur = 0)
    {
        return Equation::lire(QString::fromUtf8(code), centree, taille, largeur);
    }
    // Contour de ce qui est dessiné, ou d'une seule couleur, en pixels de l'image.
    static QRect encre(const QImage &i, const QRect &ou, const std::function<bool(QColor)> &garder)
    {
        QRect r;
        for (int y = ou.top(); y <= ou.bottom(); ++y)
            for (int x = ou.left(); x <= ou.right(); ++x)
                if (garder(i.pixelColor(x, y)))
                    r |= QRect(x, y, 1, 1);
        return r;
    }
    static std::unique_ptr<MdVue> page(const char *texte, QSize taille = {900, 600}, double zoom = 1.1)
    {
        auto v = std::make_unique<MdVue>();
        v->resize(taille);
        v->definirZoom(zoom);
        v->definirDocument(Markdown::lire(QString::fromUtf8(texte)));
        v->show();
        (void)QTest::qWaitForWindowExposed(v.get());
        return v;
    }
    // Place, dans la fenêtre, de chaque équation ou de ce qui la remplace.
    static QVector<QRectF> objets(const MdVue &v)
    {
        QVector<QRectF> r;
        for (QTextBlock b = v.document()->begin(); b.isValid(); b = b.next()) {
            const QPointF o = v.document()->documentLayout()->blockBoundingRect(b).topLeft() - QPointF(0, v.verticalScrollBar()->value());
            for (int i = 0; i < b.text().size(); ++i)
                if (b.text()[i] == QChar::ObjectReplacementCharacter) {
                    const QTextLine l = b.layout()->lineForTextPosition(i);
                    const double x = l.cursorToX(i);
                    r << QRectF(o + QPointF(x, l.y()), QSizeF(l.cursorToX(i + 1) - x, l.height()));
                }
        }
        return r;
    }
    static bool proche(QColor a, QColor b) { return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue()) < 60; }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", (m_dir.path() + "/config").toUtf8());
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nulle/part");
        Theme::instance().demarrer(); // avec le style de l'application
    }

    void reconnues_data()
    {
        QTest::addColumn<QString>("code");
        const char *codes[] = {
            "\\rho", "\\rho = \\frac{\\pi\\, L\\, d^2}{E_s \\cos\\theta_s}", "\\text{NDVI} = \\frac{\\rho_{\\text{PIR}} - \\rho_{\\text{R}}}{\\rho_{\\text{PIR}} + \\rho_{\\text{R}}}",
            "\\int_0^\\infty e^{-x^2}\\,dx = \\frac{\\sqrt{\\pi}}{2}", "\\mathbf{A} = \\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix}",
            "f(x) = \\begin{cases} 1 & \\text{si } x \\ge 0 \\\\ 0 & \\text{sinon} \\end{cases}", "\\text{réflectance été à œuvre}", "\\lambda = 0{,}55\\ \\mu\\mathrm{m}",
            "\\text{550 µm, angle α}", "α + β ≤ Γ", "\\operatorname{argmax}_\\theta \\mathcal{L}(\\theta)", "\\begin{aligned} a &= b \\\\ &= c \\end{aligned}",
            "\\begin{align*} a &= b \\\\ c &= d \\end{align*}", "\\begin{equation} a = b \\tag{1} \\end{equation}", "\\bm{x}^\\top \\boldsymbol{\\beta}", "\\hat{\\sigma}^2 + \\bar z + \\vec{E}",
            "\\left\\| \\frac{x}{y} \\right\\|", "\\mathbb{R}^n \\ni x \\xrightarrow{n \\to \\infty} y", "\\sum_{i=1}^{n} x_i", "\\sum\\limits_{i} x_i", "\\frac{}{x}", "x'", "\\sqrt[3]{x}",
            "a % un commentaire\n+ b"};
        for (const char *c : codes)
            QTest::newRow(c) << QString::fromUtf8(c);
    }
    void reconnues()
    {
        QFETCH(QString, code);
        for (bool centree : {false, true}) {
            const auto e = Equation::lire(code, centree, 40);
            QVERIFY(e);
            // Ce qui est dessiné tient dans la place annoncée, quel que soit l'écran, et prend la couleur demandée.
            QRect avant;
            for (double ppp : {96., 300.}) {
                QImage i(int(e->largeur()) + 80, int(e->hauteur() + e->profondeur()) + 80, QImage::Format_ARGB32);
                i.setDotsPerMeterX(int(ppp / 0.0254));
                i.setDotsPerMeterY(int(ppp / 0.0254));
                i.fill(Qt::white);
                QPainter g(&i);
                e->dessiner(&g, {40, 40 + e->hauteur()}, QColor(0, 0, 200));
                QCOMPARE(g.transform(), QTransform());
                g.end();
                const QRect r = encre(i, i.rect(), [](QColor c) { return c.red() < 128; });
                QVERIFY(!r.isEmpty());
                QVERIFY2(QRect(36, 36, int(e->largeur()) + 9, int(e->hauteur() + e->profondeur()) + 9).contains(r), qPrintable(QString("%1,%2 %3x%4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height())));
                QVERIFY(encre(i, i.rect(), [](QColor c) { return c.blue() < 190; }).isEmpty());
                QVERIFY(avant.isNull() || avant == r);
                avant = r;
            }
        }
    }

    void refusees()
    {
        for (const char *c : {"\\inconnue x", "\\frac{a}", "x^", "x_", "{a", "a}", "\\sqrt", "a & b", "\\begin{pmatrix} a", "\\begin{inconnu} a \\end{inconnu}", "\\left( a", "\\limits", "", " ",
                              "\\newcommand{\\a}{b} \\a", "\\def\\a{b}", "\\textcolor{inconnue}{x}", "\\includegraphics{/etc/passwd}", "\\multicolumn{3}{c}{x}", "a\\"})
            QVERIFY2(!lire(c) && !lire(c, true), c);
    }

    // Aucune équation ne doit pouvoir fermer l'application, ni la bloquer.
    void pieges()
    {
        const auto n = [](const char *s, int fois) { return QByteArray(s).repeated(fois); };
        const QList<QByteArray> codes{
            n("{", 3000), n("\\sqrt", 700), n("\\sqrt{", 500) + n("}", 500), n("\\hat{", 50) + "x" + n("}", 50), n("\\undertilde{", 55) + "x" + n("}", 55), n("\\left(", 500) + n("\\right)", 500),
            n("x^{", 55) + "x" + n("}", 55), n("\\begin{matrix}", 100) + "x" + n("\\end{matrix}", 100), "\\begin{array}{*{100000000}{c}}a\\end{array}", "\\begin{array}{*{99}{*{99}{*{99}{c}}}}a\\end{array}",
            "\\begin{matrix}{a & b}\\\\\\hline\\end{matrix}", "\\begin{array}{ccc@{x}}&b\\\\c&d&e\\end{array}", "\\rule{1e30em}{1e30em}", "\\hspace{1e38em}x", "\\genfrac{(}{)}{0pt}{99}{a}{b}",
            "\\roman{2000000000}", "\\big\\boxdot", "\\textsc{(\xc3\xa9}", "\xf0\x9f\x98\x80\\\xf0\x9f\x98\x80", n("x", 5000), n("x&", 1000), "\\color{", "\\mathbin{}\\limits_{}^{}"};
        QElapsedTimer t;
        t.start();
        QImage i(300, 100, QImage::Format_ARGB32);
        for (const QByteArray &c : codes)
            for (bool centree : {false, true})
                if (const auto e = Equation::lire(QString::fromUtf8(c), centree, 16, 200)) {
                    QPainter g(&i);
                    e->dessiner(&g, {5, 50}, Qt::black);
                    QVERIFY2(e->largeur() <= 200.01 && std::isfinite(e->hauteur() + e->profondeur()), c.left(40));
                }
        QVERIFY2(t.elapsed() < 20000, qPrintable(QString::number(t.elapsed())));
    }

    void sansEffetSurLesSuivantes()
    {
        // Le nom change à chaque fois : une équation déjà lue n'est pas relue.
        const auto largeur = [](const QString &fin) { return Equation::lire("f(x,y) \\iff a = b, c" + fin, false, 40)->largeur(); };
        const double avant = largeur("");
        for (const char *c : {"0{,}5", "a {=} b", "{\\iff}", "\\mathbin{,}", "\\begin{smallmatrix} a \\end{smallmatrix}", "\\big,", "{\\bf x}", "\\int\\limits_a", "\\inconnue", "{\\bf \\inconnue"})
            (void)lire(c);
        QCOMPARE(largeur(" "), avant);
        QVERIFY(lire("\\begin{smallmatrix} a \\end{smallmatrix} xxxxxxxx")->largeur() > lire("xxxxxxxx")->largeur()); // la suite n'est pas rapetissée
        QVERIFY(lire("0{,}5")->largeur() < lire("0,5")->largeur()); // la virgule décimale n'est pas suivie d'une espace
    }

    void surLaLigne()
    {
        for (const char *t : {"x $x$ x", "x $x\\frac{a}{b}$ x", "x $x_{\\frac{a}{b}}$ x", "x $x\\sqrt{\\frac{\\frac{a}{b}}{c}}$ x"}) {
            const auto v = page(t, {900, 300}, 3);
            const QImage i = v->grab().toImage();
            const QRectF o = objets(*v).value(0);
            const QColor fond = i.pixelColor(2, 2);
            const auto trace = [&](QColor c) { return !proche(c, fond); };
            const double r = i.devicePixelRatio();
            const auto zone = [&](double de, double a) { return encre(i, QRectF(de * r, 0, (a - de) * r, i.height()).toRect(), trace); };
            const QRect avant = zone(0, o.left() - 1), dedans = zone(o.left(), o.left() + 20), apres = zone(o.right() + 1, v->width() - 30);
            QVERIFY(avant.height() > 10 && dedans.height() > 10);
            QVERIFY2(std::abs(avant.bottom() - dedans.bottom()) <= 1, qPrintable(QString("%1 : %2 %3").arg(t).arg(avant.bottom()).arg(dedans.bottom())));
            QCOMPARE(apres.bottom(), avant.bottom());
        }
    }

    // Une équation seule dans sa cellule est à la hauteur du texte des cellules voisines.
    void dansUnTableau()
    {
        const auto v = page("| x | $x$ | $x^2_{dB}$ | $x\\frac{a}{b}$ | x $x$ |\n|---|---|---|---|---|\n| x | $x$ | $x^2_{dB}$ | $x\\frac{a}{b}$ | x $x$ |\n", {900, 300}, 2);
        const QImage i = v->grab().toImage();
        const auto l = objets(*v);
        QCOMPARE(l.size(), 8);
        for (int rangee : {0, 1}) {
            const QRectF premiere = l[rangee * 4];
            const QColor fond = i.pixelColor(int(premiere.left()) - 5, int(premiere.center().y()));
            QVector<int> bas;
            for (int k = 0; k < 4; ++k)
                bas << encre(i, QRect(int(l[rangee * 4 + k].left()), int(premiere.top()) - 5, 14, 45), [&](QColor c) { return !proche(c, fond); }).bottom();
            QVERIFY2(*std::max_element(bas.begin(), bas.end()) - *std::min_element(bas.begin(), bas.end()) <= 2,
                     qPrintable(QString("%1 %2 %3 %4").arg(bas[0]).arg(bas[1]).arg(bas[2]).arg(bas[3])));
        }
    }

    void centreeDansUnParagraphe()
    {
        const auto v = page("Avant\n$$\\frac{a}{b}$$\naprès", {900, 300});
        const auto l = objets(*v);
        QCOMPARE(l.size(), 1);
        QVERIFY(std::abs(l[0].center().x() - v->viewport()->width() / 2.0) <= 1);
        const QTextBlock b = v->document()->begin();
        QCOMPARE(b.layout()->lineCount(), 3); // sur sa propre ligne, sans ligne vide
        QCOMPARE(b.text().replace(QChar::LineSeparator, u'|'), QString("Avant|") + QChar(QChar::ObjectReplacementCharacter) + "|après");
    }

    void couleursEtZoom()
    {
        for (bool sombre : {true, false}) {
            Theme::instance().definirInterface(sombre ? Theme::Sombre : Theme::Claire);
            const auto v = page("$$\\blacksquare$$\n\n[$\\blacksquare$](https://exemple.fr)\n\n$$\\inconnue$$");
            const QImage i = v->grab().toImage();
            const auto l = objets(*v);
            QCOMPARE(l.size(), 3);
            const QRect ici = encre(i, l[0].toRect(), [&](QColor c) { return proche(c, Theme::couleurs().encre); });
            QVERIFY(ici.width() > 5);
            QVERIFY(std::abs(l[0].center().x() - v->viewport()->width() / 2.0) <= 1);
            QVERIFY(encre(i, l[1].toRect(), [&](QColor c) { return proche(c, Theme::couleurs().lien); }).width() > 5);
            QVERIFY(l[2].width() > 60); // montrée telle qu'écrite
            v->definirZoom(2.2);
            QVERIFY(std::abs(objets(*v)[1].width() / l[1].width() - 2) < 0.02);
        }
        Theme::instance().definirInterface(Theme::Ubuntu);
    }

    void tropLarge()
    {
        QByteArray longue = "a_0";
        for (int i = 1; i < 60; ++i)
            longue += " + a_{" + QByteArray::number(i) + "}";
        const QByteArray bloc = "\\underbrace{" + longue + "}"; // ne se coupe pas : réduite
        const QByteArray texte = "$$" + longue + "$$\n\n$$" + bloc + "$$\n\n> [!note] a\n> $$" + longue + "$$\n\n| a | b |\n|---|---|\n| $" + longue + "$ | mot |\n| x | $" + bloc + "$ |\n";
        for (int large : {300, 700, 1500}) {
            const auto v = page(texte, {large, 600});
            QCOMPARE(v->horizontalScrollBar()->maximum(), 0);
            const auto l = objets(*v);
            QCOMPARE(l.size(), 5);
            for (const QRectF &r : l)
                QVERIFY2(r.left() >= 0 && r.right() <= v->viewport()->width() - 20, qPrintable(QString("%1 : %2 à %3").arg(large).arg(r.left()).arg(r.right())));
            QVERIFY(l[3].right() < l[4].left()); // chacune reste dans sa colonne
            v->resize(large + 200, 600);
            QTest::qWait(1);
            QVERIFY(objets(*v)[0].width() >= l[0].width() - 60);
        }
    }

    void copier()
    {
        const auto v = page("Avant $x^2$ et $\\inconnue$.\n\n$$\\frac{a}{b}$$");
        v->selectAll();
        v->copy();
        QCOMPARE(QGuiApplication::clipboard()->text(), QString("Avant $x^2$ et $\\inconnue$.\n$$\\frac{a}{b}$$"));
    }
};

QTEST_MAIN(TestEquations)
#include "test_equations.moc"
