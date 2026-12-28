#pragma once
#include <QImage>
#include <QObject>
#include <QSize>
#include <QThreadPool>
#include <atomic>
#include <memory>

// Premières pages en réduction, faites en arrière-plan et gardées dans
// ~/.config/pdfCoffre : « vignettes » pour l'accueil, « couvertures », plus
// petites et plus nombreuses, pour l'arborescence et les onglets.
class Vignettes : public QObject
{
    Q_OBJECT
public:
    enum Format { Grande, Petite };
    explicit Vignettes(QObject *parent = nullptr, Format format = Grande);
    ~Vignettes() override;

    void demander(const QString &pdf); // répond toujours par prete(), sauf abandon
    void abandonner();
    static void effacer(); // toutes celles qui sont gardées
    static QString fichier(const QString &pdf, Format format = Grande); // où elle est gardée

signals:
    // image vide si impossible ; pages : 0 si inconnu ; vrai : chemin sans lien symbolique
    void prete(const QString &pdf, const QImage &image, int pages, const QString &vrai);

private:
    static QImage obtenir(const QString &pdf, Format format, std::atomic_bool &stop);
    static void nettoyer(Format format);

    Format m_format;
    QThreadPool m_fils;
    std::shared_ptr<std::atomic_bool> m_jeton = std::make_shared<std::atomic_bool>(false);
};
