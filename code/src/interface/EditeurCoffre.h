#pragma once
#include "coffre/Coffre.h"
#include <QDialog>
#include <functional>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

// Création et modification d'un coffre : son nom et sa liste de dossiers.
class EditeurCoffre : public QDialog
{
    Q_OBJECT
public:
    // choisir : demande un dossier à l'utilisateur ; vide s'il renonce.
    EditeurCoffre(const Coffre &coffre, std::function<QString()> choisir, QWidget *parent = nullptr);

    Coffre resultat() const;
    bool ajouterDossier(const QString &chemin); // faux s'il y est déjà
    void retirerSelection();
    void definirNom(const QString &nom);
    QString avertissement() const;
    bool valide() const;

private:
    QStringList dossiers() const;
    void verifier();

    Coffre m_coffre;
    QLineEdit *m_nom;
    QListWidget *m_liste;
    QLabel *m_avertissement;
    QPushButton *m_retirer, *m_ok;
    QString m_refus;
};
