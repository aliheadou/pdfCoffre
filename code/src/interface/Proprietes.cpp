#include "Proprietes.h"
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLocale>
#include <QPageSize>
#include <QPushButton>
#include <QVBoxLayout>

Proprietes::Proprietes(const QString &chemin, QWidget *parent) : QDialog(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Propriétés"));
    m_lignes = new QFormLayout;
    m_lignes->setHorizontalSpacing(18);
    m_lignes->setVerticalSpacing(9);
    m_lignes->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    m_lignes->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto *boutons = new QDialogButtonBox(this);
    boutons->addButton(tr("Fermer"), QDialogButtonBox::RejectRole);
    connect(boutons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(22, 20, 22, 16);
    l->setSpacing(18);
    l->addLayout(m_lignes);
    l->addStretch(1);
    l->addWidget(boutons);
    setMinimumWidth(520);

    const QFileInfo f(chemin);
    ajouter(tr("Nom :"), f.fileName());
    ajouter(tr("Emplacement :"), f.path());
    if (f.exists()) {
        ajouter(tr("Taille :"), QLocale(QLocale::French).formattedDataSize(f.size(), 1, QLocale::DataSizeSIFormat));
        ajouter(tr("Modifié :"), date(f.lastModified()));
    } else {
        ajouter(tr("Taille :"), tr("fichier introuvable"));
    }
}

void Proprietes::ajouter(const QString &nom, const QString &valeur)
{
    if (valeur.isEmpty())
        return;
    auto *n = new QLabel(nom, this);
    n->setForegroundRole(QPalette::PlaceholderText);
    auto *v = new QLabel(valeur, this);
    v->setTextFormat(Qt::PlainText);
    v->setWordWrap(true);
    v->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->setCursor(Qt::IBeamCursor);
    m_lignes->addRow(n, v);
}

void Proprietes::showEvent(QShowEvent *e)
{
    resize(width(), layout()->totalHeightForWidth(width())); // les textes sur plusieurs lignes ne sont connus que maintenant
    QDialog::showEvent(e);
}

QStringList Proprietes::lignes() const
{
    QStringList r;
    const auto texte = [this](int i, QFormLayout::ItemRole role) { return static_cast<QLabel *>(m_lignes->itemAt(i, role)->widget())->text(); };
    for (int i = 0; i < m_lignes->rowCount(); ++i)
        r << texte(i, QFormLayout::LabelRole) + u' ' + texte(i, QFormLayout::FieldRole);
    return r;
}

QString Proprietes::date(const QDateTime &quand)
{
    return quand.isValid() ? QLocale(QLocale::French).toString(quand.toLocalTime(), QStringLiteral("d MMMM yyyy 'à' H:mm")) : QString();
}

QString Proprietes::format(const QSizeF &points)
{
    if (points.isEmpty())
        return {};
    const QLocale fr(QLocale::French);
    const auto mm = [&](double p) { return fr.toString(qRound(p * 25.4 / 72)); };
    const QString mesures = tr("%1 × %2 mm").arg(mm(points.width()), mm(points.height()));
    const QPageSize connu(points, QPageSize::Point, {}, QPageSize::FuzzyOrientationMatch);
    return connu.isValid() && connu.id() != QPageSize::Custom ? tr("%1 (%2)").arg(mesures, connu.key()) : mesures;
}
