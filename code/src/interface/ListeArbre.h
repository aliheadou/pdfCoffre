#pragma once
#include <QPersistentModelIndex>
#include <QTreeWidget>

// Liste arborescente de l'interface : dossiers d'un coffre ou sommaire d'un PDF.
// La colonne 1, masquée, contient le texte affiché à droite de chaque ligne.
class ListeArbre : public QTreeWidget
{
    Q_OBJECT
public:
    enum Role {
        RoleOpacite = Qt::UserRole + 50, // pour une ligne atténuée
        RoleFichier, // chemin : la ligne montre une couverture ou une icône
        RolePdf,     // vrai : couverture et avancement
        RoleVersion, // date du fichier
        RoleDetail,  // petit texte sous le nom, au lieu de l'avancement
        RoleExtrait, // la ligne montre un passage : ce texte, après celui de la colonne 0
        RoleMots,    // ce qui y est mis en évidence : QVector<std::pair<int, int>>, début et longueur
        RolePetite,  // vrai : ligne secondaire, en petit
    };
    enum Genre { Fichiers, Sommaire };
    ListeArbre(Genre genre, QWidget *parent);

    int hauteur(const QModelIndex &i) const;

signals:
    void clicMolette(QTreeWidgetItem *item); // dans un sommaire

protected:
    void drawRow(QPainter *g, const QStyleOptionViewItem &o, const QModelIndex &i) const override;
    bool viewportEvent(QEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void changeEvent(QEvent *e) override;

private:
    int niveau(const QModelIndex &i) const;
    int debut(int niveau) const; // où commence le contenu d'une ligne
    bool surChevron(const QPoint &p) const;
    void survoler(const QModelIndex &i);
    void mesurer();
    void dessinerPassage(QPainter *g, const QRect &r, const QModelIndex &i) const;
    void dessinerFichier(QPainter *g, const QRect &r, const QModelIndex &i, const QFont &nom, const QColor &encre) const;

    Genre m_genre;
    QPersistentModelIndex m_survol;
    bool m_chevron = false; // le clic en cours a commencé sur un chevron
    QFont m_petit, m_etiquette, m_numero;
    int m_ligne = 28, m_fiche = 40, m_passage = 40, m_secondaire = 24;
};
