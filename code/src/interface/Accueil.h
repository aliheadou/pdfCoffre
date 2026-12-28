#pragma once
#include "coffre/Coffre.h"
#include <QAbstractButton>
#include <QHash>
#include <QSet>
#include <QVector>

class Grille;
class QLabel;
class QPushButton;
class Vignettes;

// « aujourd'hui à 14:05 », « hier à 9:30 », « il y a 3 jours », « le 2 mars 2026 »
QString quand(const QDateTime &date, const QDateTime &maintenant = QDateTime::currentDateTime());

// Une vignette de l'accueil : un coffre ou un PDF.
class Carte : public QAbstractButton
{
    Q_OBJECT
public:
    enum Genre { UnPdf, UnCoffre };
    Carte(Genre genre, const QString &nom, const QString &detail, const QStringList &pdfs, QWidget *parent = nullptr);

    QString nom() const { return text(); }
    QString detail() const { return m_detail; }
    QStringList pdfs() const { return m_pdfs; } // dont on montre la première page
    void definirImage(const QString &pdf, const QImage &image);
    int nbImages() const { return int(m_images.size()); }
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    bool event(QEvent *) override;

private:
    void dessinerPage(QPainter &g, const QRect &cadre, const QString &pdf) const;

    Genre m_genre;
    QString m_detail;
    QStringList m_pdfs;
    QHash<QString, QImage> m_images;
};

// Accueil : reprendre, les coffres, les PDF récents.
class Accueil : public QWidget
{
    Q_OBJECT
public:
    static constexpr int MAX_RECENTS = 12;
    explicit Accueil(QWidget *parent = nullptr);

    void rafraichir(); // relit les réglages ; ne refait rien si rien n'a changé
    QVector<Carte *> coffres() const { return m_coffres; }
    QVector<Carte *> recents() const { return m_recents; }
    QPushButton *boutonReprendre() const { return m_reprendre; }

signals:
    void reprendre();
    void nouveauCoffre();
    void ouvrirPdf();
    void coffreChoisi(const QString &id);
    void reprendreAZero(const QString &id); // l'ouvrir sans ses onglets
    void pdfChoisi(const QString &chemin);
    void renommer(const QString &id);
    void modifier(const QString &id);
    void retirer(const QString &id);
    void montrer(const QString &dossier); // dans le gestionnaire de fichiers

protected:
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
    bool event(QEvent *) override;

private:
    void majReprise();
    void demanderVignettes();

    Vignettes *m_vignettes;
    QPushButton *m_reprendre;
    QLabel *m_resume, *m_sansCoffre, *m_titreRecents;
    Grille *m_grilleCoffres, *m_grilleRecents;
    QVector<Carte *> m_coffres, m_recents;
    QStringList m_etat;       // ce qui est affiché, pour ne pas le refaire
    QSet<QString> m_demandes; // vignettes demandées depuis que l'accueil est visible
};
