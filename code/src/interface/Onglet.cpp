#include "Onglet.h"
#include "Theme.h"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <algorithm>

QString Onglet::texteFil(const QString &chemin, const QString &remarque)
{
    const QFileInfo f(chemin);
    const Couleurs &c = Theme::couleurs();
    const QString t = QStringLiteral("<span style='color:%1'>%2 / </span><span style='color:%3; font-weight:500'>%4</span>")
                          .arg(c.doux.name(), f.dir().dirName().toHtmlEscaped(), c.encre.name(), f.completeBaseName().toHtmlEscaped());
    return remarque.isEmpty() ? t : t + QStringLiteral(" · ") + remarque.toHtmlEscaped();
}

qint64 Onglet::s_dernier = 0;

void Onglet::noterLecture() { m_lu = s_dernier = std::max(s_dernier + 1, QDateTime::currentMSecsSinceEpoch()); }

void Onglet::reprendreLecture(qint64 quand)
{
    m_lu = std::min(quand, QDateTime::currentMSecsSinceEpoch());
    s_dernier = std::max(s_dernier, m_lu);
}

void ActionsLien::remplir(QMenu *m, QObject *contexte) const
{
    m->addAction(Onglet::tr("Ouvrir le lien"), contexte, suivre);
    if (enFace)
        m->addAction(Onglet::tr("Ouvrir à côté") + u'\t' + Onglet::tr("Clic molette"), contexte, enFace);
    if (dansOnglet)
        m->addAction(Onglet::tr("Ouvrir dans un nouvel onglet"), contexte, dansOnglet);
    auto *a = m->addAction(Onglet::tr("Copier le lien"));
    a->setEnabled(bool(copier));
    if (copier)
        QObject::connect(a, &QAction::triggered, contexte, copier);
}
