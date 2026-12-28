#pragma once
#include "PdfTypes.h"
#include <QMutex>
#include <QSet>
#include <QThread>
#include <QWaitCondition>
#include <atomic>
#include <deque>
#include <functional>
#include <memory>

namespace Poppler { class Document; }
struct DemandeApercu;

// Fil d'exécution propriétaire d'un document Poppler. Tout accès au document
// passe par ce fil : l'interface ne se bloque jamais et Poppler n'est
// jamais appelé par deux fils sur le même document.
class PdfTravail : public QThread
{
    Q_OBJECT
public:
    explicit PdfTravail(QObject *parent = nullptr);
    ~PdfTravail() override;
    static void preparerPoppler(); // avant de s'en servir dans plusieurs fils

    // Ce que donne la lecture du fichier.
    enum Etat { Lu, Absent, Incomplet, Illisible, Verrouille };
    Q_ENUM(Etat)

    void charger(const QString &chemin, const QString &motDePasse = {});
    // Relit le fichier s'il a changé, ou si « force ». Le document en place est
    // gardé tant que le nouveau n'est pas entier et lisible.
    void recharger(const QString &chemin, bool force);
    // Remplace toutes les demandes de rendu en attente, par ordre de priorité.
    void demanderRendus(const QVector<PdfRendu> &demandes);
    void demanderLiens(int page);
    void demanderMots(int page);
    void demanderProprietes();
    void demanderApercu(const DemandeApercu &demande);
    void resoudre(const QString &nom);
    // Tous les endroits où se trouve l'un des termes. lignes : même coupé par un retour à la ligne.
    void chercher(int numero, const QStringList &termes, int premierePage, bool lignes = false);
    void arreterRecherche();

signals:
    void charge(const PdfInfos &infos);
    void motDePasseRequis(bool dejaEssaye);
    void echec(const QString &message);
    void recharge(const PdfInfos &infos);
    void verifie(PdfTravail::Etat etat); // après recharger() ; Lu : à jour
    void renduPret(const PdfRendu &demande, const QImage &image);
    void liensPrets(int page, const QVector<PdfLien> &liens);
    void motsPrets(int page, const QVector<PdfMot> &mots);
    void proprietesPretes(const PdfProprietes &proprietes);
    void apercuPret(int numero, const QImage &image); // nulle : rien à montrer
    void nomResolu(const QString &nom, const PdfDest &dest);
    void trouve(int numero, int page, const QVector<QRectF> &zones);
    void rechercheFinie(int numero);

protected:
    void run() override;

private:
    struct Recherche {
        int numero = 0;
        QStringList termes;
        int page = 0;
        int restantes = 0;
        bool lignes = false;
        bool premiere = true; // page
    };
    // Reconnaît une version d'un fichier.
    struct Empreinte {
        quint64 disque = 0, noeud = 0;
        qint64 taille = -1, date = 0;
        static Empreinte de(const QString &chemin); // taille -1 : absent
        bool operator==(const Empreinte &) const = default;
    };
    struct Version {
        std::unique_ptr<Poppler::Document> doc;
        PdfInfos infos;
        Empreinte empreinte;
        bool entier = false;    // finit par la marque de fin des PDF
        bool enMemoire = false; // sinon, lu au fur et à mesure dans le fichier
    };
    void ajouter(std::function<void()> tache);
    Etat lire(const QString &chemin, const QString &motDePasse, bool exigerFin, Version &v);
    void adopter(Version &&v, const QString &chemin, const QString &motDePasse);
    Poppler::Document *document() const; // nul s'il n'est plus lisible
    void faireCharger(const QString &chemin, const QString &motDePasse);
    void faireRecharger(const QString &chemin, bool force);
    void faireRendu(const PdfRendu &demande);

    QMutex m_verrou;
    QWaitCondition m_reveil;
    std::deque<std::function<void()>> m_taches;
    std::deque<PdfRendu> m_rendus;
    PdfRendu m_enCours;
    Recherche m_recherche;
    std::atomic_bool m_fin{false};
    std::atomic_bool m_abandon{false};

    // Utilisés seulement dans run().
    std::unique_ptr<Poppler::Document> m_doc;
    QString m_chemin, m_motDePasse;
    Empreinte m_empreinte;
    bool m_entier = false, m_enMemoire = false, m_verrouille = false;
};
