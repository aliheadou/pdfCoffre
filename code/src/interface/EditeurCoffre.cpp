#include "EditeurCoffre.h"
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>

EditeurCoffre::EditeurCoffre(const Coffre &coffre, std::function<QString()> choisir, QWidget *parent) : QDialog(parent), m_coffre(coffre)
{
    setWindowTitle(coffre.id.isEmpty() ? tr("Nouveau coffre") : tr("Modifier le coffre"));
    resize(620, 420);
    m_nom = new QLineEdit(coffre.nom, this);
    m_liste = new QListWidget(this);
    m_liste->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_liste->setDragDropMode(QAbstractItemView::InternalMove); // l'ordre est celui de l'arborescence
    m_liste->setTextElideMode(Qt::ElideMiddle);
    auto *ajouter = new QPushButton(tr("Ajouter un dossier…"), this);
    m_retirer = new QPushButton(tr("Retirer de la liste"), this);
    m_avertissement = new QLabel(this);
    m_avertissement->setWordWrap(true);
    m_avertissement->setTextFormat(Qt::PlainText);
    auto *note = new QLabel(tr("Un coffre est une simple liste de dossiers : rien n'est déplacé, copié ni effacé."), this);
    note->setWordWrap(true);
    auto *boutons = new QDialogButtonBox(this);
    m_ok = boutons->addButton(coffre.id.isEmpty() ? tr("Créer") : tr("Enregistrer"), QDialogButtonBox::AcceptRole);
    boutons->addButton(tr("Annuler"), QDialogButtonBox::RejectRole);

    auto *nom = new QFormLayout;
    nom->addRow(tr("Nom :"), m_nom);
    auto *ligne = new QHBoxLayout;
    ligne->addWidget(ajouter);
    ligne->addWidget(m_retirer);
    ligne->addStretch(1);
    auto *l = new QVBoxLayout(this);
    l->addLayout(nom);
    l->addWidget(m_liste, 1);
    l->addLayout(ligne);
    l->addWidget(m_avertissement);
    l->addWidget(note);
    l->addWidget(boutons);

    for (const QString &d : coffre.dossiers)
        ajouterDossier(d);
    connect(ajouter, &QPushButton::clicked, this, [this, choisir] {
        const QString d = choisir();
        if (!d.isEmpty())
            ajouterDossier(d);
    });
    connect(m_retirer, &QPushButton::clicked, this, &EditeurCoffre::retirerSelection);
    connect(m_nom, &QLineEdit::textChanged, this, &EditeurCoffre::verifier);
    connect(m_liste, &QListWidget::itemSelectionChanged, this, &EditeurCoffre::verifier);
    connect(boutons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(boutons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    verifier();
}

QStringList EditeurCoffre::dossiers() const
{
    QStringList r;
    for (int i = 0; i < m_liste->count(); ++i)
        r << m_liste->item(i)->data(Qt::UserRole).toString();
    return r;
}

bool EditeurCoffre::ajouterDossier(const QString &chemin)
{
    const QString d = QDir::cleanPath(QDir(chemin).absolutePath());
    m_refus.clear();
    for (const QString &x : dossiers())
        if (Coffres::memeDossier(x, d)) {
            m_refus = tr("Ce dossier est déjà dans la liste : %1").arg(x);
            verifier();
            return false;
        }
    auto *i = new QListWidgetItem(QDir(d).exists() ? d : tr("%1  (introuvable)").arg(d), m_liste);
    i->setData(Qt::UserRole, d);
    i->setToolTip(d.toHtmlEscaped());
    if (m_nom->text().trimmed().isEmpty())
        m_nom->setText(QDir(d).dirName());
    verifier();
    return true;
}

void EditeurCoffre::retirerSelection()
{
    qDeleteAll(m_liste->selectedItems());
    m_refus.clear();
    verifier();
}

void EditeurCoffre::definirNom(const QString &nom) { m_nom->setText(nom); }
QString EditeurCoffre::avertissement() const { return m_avertissement->text(); }
bool EditeurCoffre::valide() const { return m_ok->isEnabled(); }

void EditeurCoffre::verifier()
{
    QStringList a = Coffres::chevauchements(dossiers());
    if (!a.isEmpty())
        a << tr("C'est permis : ses fichiers apparaîtront aux deux endroits de l'arborescence, mais une seule fois dans les recherches.");
    if (!m_refus.isEmpty())
        a.prepend(m_refus);
    m_avertissement->setText(a.join(u'\n'));
    m_avertissement->setVisible(!a.isEmpty());
    m_retirer->setEnabled(!m_liste->selectedItems().isEmpty());
    m_ok->setEnabled(!m_nom->text().trimmed().isEmpty() && m_liste->count() > 0);
}

Coffre EditeurCoffre::resultat() const
{
    Coffre c = m_coffre;
    c.nom = m_nom->text().trimmed();
    c.dossiers = dossiers();
    return c;
}
