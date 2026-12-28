#pragma once
#include <QTimer>
#include <QWidget>

class QLabel;
class QLineEdit;

// Recherche de texte dans l'onglet affiché : champ de saisie, passage d'un
// résultat à l'autre et nombre de résultats.
class BarreRecherche : public QWidget
{
    Q_OBJECT
public:
    BarreRecherche(const QString &invite, QWidget *parent);

    void ouvrir(bool relancer); // relancer : le texte déjà saisi n'a pas de résultats affichés
    void montrer(const QString &texte); // dont les résultats sont déjà demandés
    bool fermer();              // faux si elle n'était pas ouverte
    void compter(int courant, int total, bool finie);

signals:
    void chercher(const QString &texte); // vide : arrêter
    void aller(bool avant);
    void fermee();

private:
    void suivant(bool avant);

    QLineEdit *m_texte;
    QLabel *m_compte;
    QTimer m_frappe;
};
