#pragma once
#include <QDialog>

class QFormLayout;

// Ce que l'on sait d'un fichier ouvert : une ligne par renseignement, dont le
// texte peut être sélectionné.
class Proprietes : public QDialog
{
    Q_OBJECT
public:
    // Commence par le nom, l'emplacement, la taille et la date du fichier.
    Proprietes(const QString &chemin, QWidget *parent);

    void ajouter(const QString &nom, const QString &valeur); // sans effet si elle est vide
    QStringList lignes() const; // « nom valeur »

    static QString date(const QDateTime &quand);
    static QString format(const QSizeF &points); // d'une page : « 210 × 297 mm (A4) »

protected:
    void showEvent(QShowEvent *) override;

private:
    QFormLayout *m_lignes;
};
