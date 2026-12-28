#pragma once
#include <QDateTime>
#include <QImage>
#include <QMetaType>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVector>

// Destination dans un PDF. page : à partir de 0, -1 si inconnue.
// haut, gauche : fractions de la page, -1 si non précisées.
struct PdfDest {
    int page = -1;
    double haut = -1;
    QString nom;
    double gauche = -1;
};

struct PdfLien {
    enum Genre { Interne, AutrePdf, Adresse, Lancement, Action };
    Genre genre = Interne;
    QRectF zone; // fractions de la page
    QString cible;
    PdfDest dest;
    int action = 0;
};

struct PdfTitre {
    QString texte;
    QString fichier;
    QString adresse;
    PdfDest dest;
    bool ouvert = false;
    QVector<PdfTitre> enfants;
};

struct PdfInfos {
    QString chemin;
    QString titre;
    QVector<QSizeF> tailles; // en points
    QStringList etiquettes;  // numéros imprimés
    QVector<PdfTitre> sommaire;
    int nbPages() const { return int(tailles.size()); }
};

// Ce que le PDF dit de lui-même ; un texte vide ou une date nulle : rien.
struct PdfProprietes {
    QString titre, auteur, sujet, motsCles, logiciel, producteur, version;
    QDateTime cree, modifie;
    bool protege = false; // chiffré, avec ou sans mot de passe à saisir
};

struct PdfMot {
    QString texte;
    QRectF boite; // en points
    QVector<QRectF> lettres;
    bool espaceApres = false;
};

// Demande de rendu d'une zone de page. echelle : pixels par point.
struct PdfRendu {
    int page = -1;
    double echelle = 1;
    QRect zone;
    int rotation = 0; // quarts de tour, sens horaire
    bool inverse = false; // clair et sombre échangés
    bool operator==(const PdfRendu &) const = default;
};

Q_DECLARE_METATYPE(PdfInfos)
Q_DECLARE_METATYPE(PdfProprietes)
Q_DECLARE_METATYPE(PdfDest)
Q_DECLARE_METATYPE(PdfRendu)
