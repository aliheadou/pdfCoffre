#pragma once
#include <QString>
#include <functional>

class QDialog;
class QWidget;

// Fenêtres du menu « Aide ». Elles se détruisent en se fermant ; ouvrir : suit
// un lien vers le web.
namespace Aide {
using Ouvrir = std::function<void(const QString &adresse)>;
inline const QString SITE = QStringLiteral("https://github.com/aliheadou/pdfCoffre");
inline const QString PROBLEMES = SITE + QStringLiteral("/issues");

QDialog *priseEnMain(QWidget *parent, const Ouvrir &ouvrir);
QDialog *aPropos(QWidget *parent, const Ouvrir &ouvrir);
}
