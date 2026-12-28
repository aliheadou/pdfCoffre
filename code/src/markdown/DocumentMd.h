#pragma once
#include <QString>
#include <QStringList>
#include <QVector>
#include <memory>

// Un fichier markdown, avec la syntaxe d'Obsidian, sous forme d'arbre.
namespace Markdown {

// Portion de texte sur une ligne.
struct Morceau {
    enum Genre { Texte, Image, Equation, Saut };
    enum Style { Gras = 1, Italique = 2, Barre = 4, Code = 8 };
    Genre genre = Texte;
    int style = 0;
    QString texte = {};  // d'une image : ce qui la décrit ; d'une équation : son code LaTeX
    QString lien = {};   // cible, telle qu'écrite ; vide : pas un lien
    bool wiki = false;   // cible écrite [[…]], donc sans %20
    QString image = {};  // chemin ou nom, tel qu'écrit
    int largeur = 0;     // voulue pour l'image, en pixels ; 0 : la sienne
    bool centree = false; // équation $$…$$
};

struct Noeud {
    enum Genre { Racine, Titre, Paragraphe, Liste, Element, Citation, Appel, Code, Filet, Table, Rangee, Cellule };
    Genre genre = Racine;
    int niveau = 0;     // d'un titre, de 1 à 6
    int debut = -1;     // premier numéro d'une liste ; -1 : puces
    bool serree = true; // liste sans lignes vides
    enum Tache { Aucune, AFaire, Faite } tache = Aucune; // case à cocher
    bool entete = false; // cellule de la première rangée
    Qt::Alignment alignement = Qt::AlignLeft;
    QString type; // d'un appel (« callout ») : note, abstract…
    bool pliable = false, replie = false;
    QStringList ancres; // ^id
    int numero = -1; // rang parmi les nœuds qui ont leur propre texte (voir Document::feuilles)
    QVector<Morceau> texte;
    QVector<Noeud> enfants;

    bool aTexte() const;
    int premiere() const; // numéro du premier texte qu'il contient, ou le sien ; -1 : aucun
    QString brut() const; // tel qu'affiché ; une image ou une équation compte pour un caractère
};

// Un nœud qui a son propre texte, dans l'ordre du fichier.
struct Feuille {
    const Noeud *noeud;
    QString texte;        // noeud->brut()
    QVector<int> appels;  // numéros des appels qui la contiennent, du plus large au plus proche
};

struct Document {
    QString source;
    Noeud racine;
    QVector<Feuille> feuilles;

    int titre(const QString &nom) const; // numéro de ce titre ; -1 : absent
    int bloc(const QString &id) const;   // numéro du bloc ^id
    QStringList images() const;          // chemins ou noms, sans doublon ni adresse web
    // Pour chaque feuille de l'ancienne version, la même ou la plus proche dans la nouvelle.
    static QVector<int> correspondance(const Document &ancien, const Document &nouveau);
};

std::shared_ptr<const Document> lire(const QString &source);
QString decoder(const QByteArray &contenu); // UTF-8, ou à défaut Latin-1

bool estAdresse(const QString &cible); // du web, ou courriel
bool estImage(const QString &nom);
}
