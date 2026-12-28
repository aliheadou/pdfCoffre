#pragma once
#include <QString>
#include <QStringList>

// Cible d'un lien vers un fichier, après analyse.
struct CibleLien {
    enum Genre { Web, Pdf, AutreFichier, Absent, Refuse };
    Genre genre = Refuse;
    QString chemin; // chemin absolu, ou adresse web
    int page = -1;  // à partir de 0
    QString nom;    // destination nommée
};

// Programme et arguments qui ouvrent un DjVu à cette page (à partir de 0) ;
// vide si on ne sait pas le demander à cette application (« org.gnome.Evince.desktop »).
QStringList commandeDjvu(const QString &application, const QString &fichier, int page);

// Analyse une cible telle qu'écrite dans un PDF : adresse web, file:, chemin
// absolu ou relatif au PDF d'origine, avec #page=N, #nameddest=X ou #X.
CibleLien analyserLien(const QString &cible, const QString &pdfOrigine);
