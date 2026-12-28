#pragma once
#include <QCache>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QVector>
#include <utility>

class Vignettes;

// Ce que l'interface montre de chaque PDF : sa couverture et l'avancement de sa
// lecture. Seuls les PDF affichés sont lus, une fois, en arrière-plan.
class Fiches : public QObject
{
    Q_OBJECT
public:
    struct Fiche {
        QImage couverture; // nulle tant qu'elle n'est pas prête, ou s'il est protégé
        int page = -1;     // dernière page lue, à partir de 0 ; -1 : jamais ouvert
        int pages = 0;     // 0 : inconnu
        bool entamee() const { return page >= 0 && pages > 0; }
    };
    static constexpr int HAUTEUR = 64; // des couvertures gardées, en pixels
    static Fiches &instance();

    // Répond tout de suite avec ce qui est connu, puis émet change(). version :
    // date du fichier ; si elle change, il est relu.
    Fiche de(const QString &pdf, qint64 version = 0);
    void relire(const QString &pdf); // le fichier a changé
    // Avancement du moment. lu : voir Onglet::lu() ; s'il est ouvert plusieurs
    // fois, une lecture plus ancienne n'efface pas une plus récente.
    void noter(const QString &pdf, int page, int pages, qint64 lu);
    void relirePositions(); // enregistrées dans les réglages

signals:
    void change(const QString &pdf); // vide : toutes

private:
    explicit Fiches(QObject *parent);
    struct Garde {
        QImage couverture;
        int pages = 0;
        QString vrai; // chemin sans lien symbolique, connu après la lecture
        qint64 version = 0;
        bool demandee = false, encore = false; // a changé pendant sa lecture
    };
    void demander(const QString &pdf);
    void poursuivre();

    Vignettes *m_vignettes;
    QCache<QString, Garde> m_gardes;
    QVector<QString> m_attente; // la dernière affichée sera lue d'abord
    int m_enCours = 0;
    QHash<QString, std::pair<int, int>> m_lus; // par vrai chemin : page, nombre de pages
    QHash<QString, qint64> m_quand;            // de même : la lecture dont vient m_lus
    QHash<QString, QString> m_vrais;           // des PDF ouverts
};
