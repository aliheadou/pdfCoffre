#include "Aide.h"
#include "markdown/DocumentMd.h"
#include "markdown/MdVue.h"
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <poppler-version.h>
#include <qpdf/QPDF.hh>

namespace {
QString tr(const char *texte) { return QCoreApplication::translate("Aide", texte); }

QDialogButtonBox *fermer(QDialog *d)
{
    auto *b = new QDialogButtonBox(d);
    b->addButton(tr("Fermer"), QDialogButtonBox::RejectRole);
    QObject::connect(b, &QDialogButtonBox::rejected, d, &QDialog::reject);
    return b;
}
} // namespace

QDialog *Aide::priseEnMain(QWidget *parent, const Ouvrir &ouvrir)
{
    auto *d = new QDialog(parent);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(tr("Prise en main"));
    d->resize(780, 720);
    auto *vue = new MdVue(d);
    QFile f(QStringLiteral(":/aide/prise_en_main.md"));
    if (f.open(QIODevice::ReadOnly))
        vue->definirDocument(Markdown::lire(QString::fromUtf8(f.readAll())));
    QObject::connect(vue, &MdVue::lienActive, d, [ouvrir](const QString &cible) { ouvrir(cible); });
    auto *l = new QVBoxLayout(d);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    l->addWidget(vue, 1);
    auto *b = fermer(d);
    b->setContentsMargins(16, 12, 16, 12);
    l->addWidget(b);
    vue->setFocus(); // les flèches font défiler
    return d;
}

QDialog *Aide::aPropos(QWidget *parent, const Ouvrir &ouvrir)
{
    auto *d = new QDialog(parent);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(tr("À propos de pdfCoffre"));
    auto *image = new QLabel(d);
    image->setPixmap(QIcon(QStringLiteral(":/pdfcoffre.svg")).pixmap(QSize(96, 96), d->devicePixelRatioF()));
    image->setAlignment(Qt::AlignTop);
    const auto lien = [](const QString &adresse, const QString &texte) { return QStringLiteral("<a href=\"%1\">%2</a>").arg(adresse, texte); };
    auto *texte = new QLabel(d);
    texte->setTextFormat(Qt::RichText);
    texte->setWordWrap(true);
    texte->setTextInteractionFlags(Qt::TextBrowserInteraction);
    texte->setText(QStringLiteral("<h2 style=\"margin:0\">pdfCoffre %1</h2><p>%2</p><p>%3<br>%4</p><p>%5</p><p>%6</p>")
                       .arg(QCoreApplication::applicationVersion(), tr("Lecteur de PDF et de markdown, organisé en coffres."), tr("© 2026 Al"),
                            tr("Logiciel libre, sans aucune garantie, sous licence %1.")
                                .arg(lien(QStringLiteral("https://www.gnu.org/licenses/gpl-3.0.html"), tr("GPL version 3"))),
                            tr("Fait avec Qt %1, Poppler %2, qpdf %3, MD4C et MicroTeX.")
                                .arg(QString::fromLatin1(qVersion()), Poppler::Version::string(), QString::fromStdString(QPDF::QPDFVersion())),
                            lien(SITE, tr("Code source et nouvelles versions"))));
    QObject::connect(texte, &QLabel::linkActivated, d, ouvrir);
    auto *haut = new QHBoxLayout;
    haut->setSpacing(22);
    haut->addWidget(image);
    haut->addWidget(texte, 1);
    auto *l = new QVBoxLayout(d);
    l->setContentsMargins(24, 22, 24, 16);
    l->setSpacing(16);
    l->addLayout(haut);
    l->addWidget(fermer(d));
    d->setMinimumWidth(540);
    return d;
}
