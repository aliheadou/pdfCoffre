#pragma once
#include <QJsonObject>
#include <QString>
#include <functional>

// Fichiers JSON de ~/.config/pdfCoffre. C'est le seul dossier où
// l'application écrit.
namespace Reglages {
QString dossier();
QJsonObject lire(const QString &nom);
// Relit, modifie et réécrit sous verrou : plusieurs fenêtres peuvent écrire.
bool modifier(const QString &nom, const std::function<void(QJsonObject &)> &changement);
}
