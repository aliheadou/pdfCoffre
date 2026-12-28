#include "BarreRecherche.h"
#include "Icones.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QShortcut>
#include <QToolButton>

BarreRecherche::BarreRecherche(const QString &invite, QWidget *parent) : QWidget(parent), m_texte(new QLineEdit(this)), m_compte(new QLabel(this))
{
    m_texte->setPlaceholderText(invite);
    m_texte->addAction(icone("chercher"), QLineEdit::LeadingPosition);
    m_texte->setClearButtonEnabled(true);
    m_texte->setMaximumWidth(360);
    m_compte->setForegroundRole(QPalette::PlaceholderText);
    m_compte->setContentsMargins(6, 0, 0, 0);
    auto *haut = boutonOutil("haut", tr("Résultat précédent (Maj+Entrée)"), this);
    auto *bas = boutonOutil("bas", tr("Résultat suivant (Entrée)"), this);
    auto *croix = boutonOutil("fermer", tr("Fermer (Échap)"), this);
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(10, 0, 10, 6);
    l->setSpacing(3);
    l->addWidget(m_texte, 1);
    l->addWidget(haut);
    l->addWidget(bas);
    l->addWidget(m_compte);
    l->addStretch(1);
    l->addWidget(croix);
    hide();

    m_frappe.setSingleShot(true);
    m_frappe.setInterval(250);
    connect(&m_frappe, &QTimer::timeout, this, [this] { emit chercher(m_texte->text().trimmed()); });
    connect(m_texte, &QLineEdit::textChanged, this, [this] { m_frappe.start(); });
    connect(haut, &QToolButton::clicked, this, [this] { suivant(false); });
    connect(bas, &QToolButton::clicked, this, [this] { suivant(true); });
    connect(croix, &QToolButton::clicked, this, &BarreRecherche::fermer);
    for (const auto touche : {Qt::Key_Return, Qt::Key_Enter}) {
        connect(new QShortcut(touche, m_texte, nullptr, nullptr, Qt::WidgetShortcut), &QShortcut::activated, this, [this] { suivant(true); });
        connect(new QShortcut(Qt::SHIFT | touche, m_texte, nullptr, nullptr, Qt::WidgetShortcut), &QShortcut::activated, this, [this] { suivant(false); });
    }
}

void BarreRecherche::suivant(bool avant)
{
    if (!m_frappe.isActive())
        return emit aller(avant);
    m_frappe.stop();
    emit chercher(m_texte->text().trimmed());
}

void BarreRecherche::ouvrir(bool relancer)
{
    show();
    m_texte->setFocus();
    m_texte->selectAll();
    if (!m_texte->text().isEmpty() && relancer)
        m_frappe.start();
}

void BarreRecherche::montrer(const QString &texte)
{
    m_texte->setText(texte);
    m_frappe.stop();
    show();
}

bool BarreRecherche::fermer()
{
    if (isHidden())
        return false;
    m_frappe.stop();
    hide();
    emit chercher({});
    emit fermee();
    return true;
}

void BarreRecherche::compter(int courant, int total, bool finie)
{
    if (m_texte->text().trimmed().isEmpty())
        m_compte->clear();
    else if (total == 0)
        m_compte->setText(finie ? tr("Aucun résultat") : tr("Recherche…"));
    else
        m_compte->setText(tr("%1 sur %2%3").arg(courant).arg(total).arg(finie ? QString() : QStringLiteral("…")));
}
