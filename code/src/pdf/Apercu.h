#pragma once
#include "PdfTypes.h"
#include <QImage>
#include <QTimer>
#include <QWidget>

namespace Poppler { class Document; }
class PdfTravail;

// Ce qu'il faut dessiner de l'endroit visé par un lien.
struct DemandeApercu {
    int numero = 0; // rendu avec l'image, pour écarter une réponse périmée
    PdfDest dest;
    double finesse = 1; // pixels de l'écran par pixel logique
    int rotation = 0;   // quarts de tour, sens horaire
    bool inverse = false;
    static constexpr QSize MAX{440, 180}; // du bloc, en pixels logiques
};

// Quelques lignes à partir de la destination, sans les marges de la page, à une
// taille lisible quel que soit le zoom ; dans une page à deux colonnes, seulement
// celle de la destination. Nulle s'il n'y a rien à montrer.
QImage dessinerApercu(Poppler::Document &doc, const DemandeApercu &demande);

// Petite fenêtre qui montre l'endroit visé par un lien quand la souris s'y arrête.
class Apercu : public QWidget
{
    Q_OBJECT
public:
    Apercu(PdfTravail *travail, QWidget *parent);

    // lien : sa place à l'écran, qui reste visible. Sans effet s'il est déjà montré.
    void montrer(const PdfDest &dest, const QString &titre, const QRect &lien, int rotation, bool inverse);
    void cacher();
    const QImage &image() const { return m_image; }
    const QString &titre() const { return m_titre; }
    // Sous le lien, ou au-dessus si la place manque, sans dépasser de l'écran.
    static QPoint place(const QRect &lien, const QSize &taille, const QRect &ecran);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    PdfTravail *m_travail;
    QTimer m_attente;
    DemandeApercu m_demande;
    QRect m_lien;
    QString m_titre;
    QImage m_image;
};
