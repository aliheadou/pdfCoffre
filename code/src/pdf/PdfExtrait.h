#pragma once
#include <QByteArray>
#include <QString>
#include <QVector>
#include <optional>

// Reprend des pages d'un PDF telles quelles : elles ne sont ni redessinées ni
// converties en images, et leur texte reste du texte.
namespace PdfExtrait {
bool protege(const QString &chemin); // chiffré, même s'il s'ouvre sans mot de passe
// pages : à partir de 0 ; vide : toutes. Le résultat n'est plus chiffré ; vide si
// le fichier ne peut pas être lu.
std::optional<QByteArray> extraire(const QString &chemin, const QString &motDePasse, const QVector<int> &pages);
}
