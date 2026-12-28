#include "PdfTravail.h"
#include "Apercu.h"
#include "Teintes.h"
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <poppler-qt6.h>
#include <sys/stat.h>

namespace {

void situer(PdfDest &r, const Poppler::LinkDestination &d)
{
    r.page = d.pageNumber() - 1;
    if (d.isChangeTop())
        r.haut = d.top();
    if (d.isChangeLeft())
        r.gauche = d.left();
}

PdfDest convertir(const Poppler::LinkDestination &d, Poppler::Document *doc)
{
    PdfDest r;
    r.nom = d.destinationName();
    situer(r, d);
    // LaTeX (hyperref) écrit « autre.pdf#page=3 » comme une destination nommée.
    if (r.page < 0 && !doc && r.nom.startsWith(u"page=")) {
        bool ok = false;
        const int n = r.nom.mid(5).toInt(&ok);
        if (ok && n > 0) {
            r.page = n - 1;
            r.nom.clear();
        }
    }
    if (r.page < 0 && doc && !r.nom.isEmpty()) {
        if (auto cible = doc->linkDestination(r.nom))
            situer(r, *cible);
    }
    return r;
}

QVector<PdfTitre> convertir(const QVector<Poppler::OutlineItem> &items, Poppler::Document *doc, int niveau)
{
    QVector<PdfTitre> r;
    if (niveau > 30) // sommaire malformé
        return r;
    for (const auto &i : items) {
        PdfTitre t;
        t.texte = i.name().simplified();
        t.fichier = i.externalFileName();
        t.adresse = i.uri();
        t.ouvert = i.isOpen();
        if (auto d = i.destination())
            t.dest = convertir(*d, t.fichier.isEmpty() ? doc : nullptr);
        if (i.hasChildren())
            t.enfants = convertir(i.children(), doc, niveau + 1);
        r.append(t);
    }
    return r;
}

// LaTeX réécrit son PDF sur place : l'ancienne version ne reste affichable que
// si elle a été lue en entier. Les autres livres, souvent gros, ne le sont pas.
bool aGarderEnMemoire(const QFileInfo &f)
{
    if (f.size() > 128 * 1024 * 1024)
        return false;
    if (f.lastModified().secsTo(QDateTime::currentDateTime()) < 2 * 24 * 3600)
        return true;
    const QString base = f.path() + u'/' + f.completeBaseName();
    for (const char *fin : {".tex", ".log", ".aux", ".synctex.gz"})
        if (QFileInfo::exists(base + QLatin1String(fin)))
            return true;
    return false;
}

} // namespace

void PdfTravail::preparerPoppler()
{
    static const bool pret = [] {
        // Poppler signale au terminal, à chaque page, des défauts sans conséquence
        // (table de linéarisation périmée...). Muet, sauf avec PDFCOFFRE_MESSAGES=1.
        if (!qEnvironmentVariableIsSet("PDFCOFFRE_MESSAGES"))
            Poppler::setDebugErrorFunction([](const QString &, const QVariant &) {}, {});
        // Poppler crée à la première page des profils de couleurs communs à tous
        // les documents, sans verrou : deux fils à la fois les libéreraient deux
        // fois. Une page vide les crée ici, dans un seul fil.
        const auto doc = Poppler::Document::loadFromData("%PDF-1.4\n1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj\n2 0 obj<</Type/Pages/Kids[3 0 R]/Count 1>>endobj\n"
                                                         "3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 9 9]>>endobj\ntrailer<</Root 1 0 R>>\n");
        if (const auto page = doc ? doc->page(0) : nullptr) {
            (void)page->textList();
            (void)page->renderToImage();
        }
        return true;
    }();
    Q_UNUSED(pret)
}

PdfTravail::PdfTravail(QObject *parent) : QThread(parent)
{
    preparerPoppler();
    start();
}

PdfTravail::~PdfTravail()
{
    {
        QMutexLocker l(&m_verrou);
        m_fin = true;
        m_abandon = true;
    }
    m_reveil.wakeAll();
    wait();
}

void PdfTravail::ajouter(std::function<void()> tache)
{
    QMutexLocker l(&m_verrou);
    m_taches.push_back(std::move(tache));
    m_reveil.wakeAll();
}

void PdfTravail::charger(const QString &chemin, const QString &motDePasse)
{
    ajouter([=, this] { faireCharger(chemin, motDePasse); });
}

void PdfTravail::demanderRendus(const QVector<PdfRendu> &demandes)
{
    QMutexLocker l(&m_verrou);
    m_rendus.clear();
    // Un rendu déjà abandonné ne peut plus être repris : il faut le refaire.
    const bool reprenable = m_enCours.page >= 0 && !m_abandon;
    bool garder = false;
    for (const auto &d : demandes) {
        if (reprenable && d == m_enCours)
            garder = true;
        else
            m_rendus.push_back(d);
    }
    m_abandon = m_enCours.page >= 0 && !garder;
    m_reveil.wakeAll();
}

void PdfTravail::recharger(const QString &chemin, bool force)
{
    ajouter([=, this] { faireRecharger(chemin, force); });
}

void PdfTravail::demanderLiens(int page)
{
    ajouter([=, this] {
        QVector<PdfLien> r;
        auto p = document() ? m_doc->page(page) : nullptr;
        if (!p)
            return;
        for (const auto &l : p->links()) {
            PdfLien x;
            x.zone = l->linkArea().normalized();
            switch (l->linkType()) {
            case Poppler::Link::Goto: {
                auto g = static_cast<const Poppler::LinkGoto *>(l.get());
                x.genre = g->isExternal() ? PdfLien::AutrePdf : PdfLien::Interne;
                x.cible = g->fileName();
                x.dest = convertir(g->destination(), g->isExternal() ? nullptr : m_doc.get());
                break;
            }
            case Poppler::Link::Browse:
                x.genre = PdfLien::Adresse;
                x.cible = static_cast<const Poppler::LinkBrowse *>(l.get())->url();
                break;
            case Poppler::Link::Execute:
                x.genre = PdfLien::Lancement;
                x.cible = static_cast<const Poppler::LinkExecute *>(l.get())->fileName();
                break;
            case Poppler::Link::Action:
                x.genre = PdfLien::Action;
                x.action = static_cast<const Poppler::LinkAction *>(l.get())->actionType();
                break;
            default:
                continue;
            }
            r.append(x);
        }
        emit liensPrets(page, r);
    });
}

void PdfTravail::demanderMots(int page)
{
    ajouter([=, this] {
        QVector<PdfMot> r;
        auto p = document() ? m_doc->page(page) : nullptr;
        if (p) {
            for (const auto &b : p->textList()) {
                PdfMot m;
                m.texte = b->text();
                m.boite = b->boundingBox();
                m.espaceApres = b->hasSpaceAfter();
                for (int i = 0; i < m.texte.size(); ++i)
                    m.lettres.append(b->charBoundingBox(i));
                r.append(m);
            }
        }
        emit motsPrets(page, r);
    });
}

void PdfTravail::demanderProprietes()
{
    ajouter([=, this] {
        PdfProprietes r;
        if (document()) {
            const auto texte = [this](const char *cle) { return m_doc->info(QLatin1String(cle)).simplified(); };
            const auto date = [this](const char *cle) { return m_doc->date(QLatin1String(cle)); };
            const auto v = m_doc->getPdfVersion();
            r = {texte("Title"), texte("Author"), texte("Subject"), texte("Keywords"), texte("Creator"), texte("Producer"),
                 QStringLiteral("%1.%2").arg(v.major).arg(v.minor), date("CreationDate"), date("ModDate"), m_doc->isEncrypted()};
        }
        emit proprietesPretes(r);
    });
}

void PdfTravail::demanderApercu(const DemandeApercu &d)
{
    ajouter([=, this] { emit apercuPret(d.numero, document() ? dessinerApercu(*m_doc, d) : QImage()); });
}

void PdfTravail::resoudre(const QString &nom)
{
    ajouter([=, this] {
        PdfDest d;
        d.nom = nom;
        if (document()) {
            if (auto c = m_doc->linkDestination(nom))
                situer(d, *c);
        }
        emit nomResolu(nom, d);
    });
}

void PdfTravail::chercher(int numero, const QStringList &termes, int premierePage, bool lignes)
{
    QMutexLocker l(&m_verrou);
    m_recherche = {numero, termes, premierePage, -1, lignes};
    m_reveil.wakeAll();
}

void PdfTravail::arreterRecherche()
{
    QMutexLocker l(&m_verrou);
    m_recherche = {};
}

PdfTravail::Empreinte PdfTravail::Empreinte::de(const QString &chemin)
{
    struct stat s;
    if (::stat(QFile::encodeName(chemin).constData(), &s) != 0 || !S_ISREG(s.st_mode))
        return {};
    return {quint64(s.st_dev), quint64(s.st_ino), qint64(s.st_size), qint64(s.st_mtim.tv_sec) * 1000000000 + s.st_mtim.tv_nsec};
}

PdfTravail::Etat PdfTravail::lire(const QString &chemin, const QString &motDePasse, bool exigerFin, Version &v)
{
    v.empreinte = Empreinte::de(chemin);
    if (v.empreinte.taille < 0)
        return Absent;
    QFile f(chemin);
    if (!f.open(QIODevice::ReadOnly))
        return Illisible;
    v.enMemoire = aGarderEnMemoire(QFileInfo(chemin));
    QByteArray contenu;
    if (v.enMemoire)
        contenu = f.readAll();
    else
        f.seek(std::max<qint64>(0, f.size() - 1024));
    // Écrite en dernier : absente d'un PDF en cours de compilation ou interrompu.
    v.entier = (v.enMemoire ? contenu.right(1024) : f.read(1024)).contains("%%EOF");
    f.close();
    if (exigerFin && !v.entier)
        return Incomplet;

    const QByteArray mdp = motDePasse.toUtf8();
    auto doc = v.enMemoire ? Poppler::Document::loadFromData(contenu, mdp, mdp) : Poppler::Document::load(chemin, mdp, mdp);
    if (!doc)
        return Illisible;
    if (doc->isLocked())
        return Verrouille;
    doc->setRenderHint(Poppler::Document::Antialiasing);
    doc->setRenderHint(Poppler::Document::TextAntialiasing);
    doc->setPaperColor(Qt::white);

    v.infos.chemin = chemin;
    v.infos.titre = doc->info(QStringLiteral("Title")).simplified();
    const int n = doc->numPages();
    for (int i = 0; i < n && !m_fin; ++i) {
        auto p = doc->page(i);
        QSizeF t = p ? p->pageSizeF() : QSizeF();
        if (t.width() < 1 || t.height() < 1)
            t = QSizeF(595, 842); // page illisible : A4 vierge
        v.infos.tailles.append(t);
        const QString e = p ? p->label() : QString();
        v.infos.etiquettes.append(e.isEmpty() ? QString::number(i + 1) : e);
    }
    v.infos.sommaire = convertir(doc->outline(), doc.get(), 0);
    v.doc = std::move(doc);
    return Lu;
}

void PdfTravail::adopter(Version &&v, const QString &chemin, const QString &motDePasse)
{
    {
        QMutexLocker l(&m_verrou);
        m_recherche = {}; // relancée par l'interface
    }
    m_doc = std::move(v.doc);
    m_empreinte = v.empreinte;
    m_entier = v.entier;
    m_enMemoire = v.enMemoire;
    m_chemin = chemin;
    m_motDePasse = motDePasse;
}

// Un document lu au fur et à mesure n'a plus de sens si son fichier est réécrit
// sur place : les pages déjà affichées restent, sans en demander d'autres.
Poppler::Document *PdfTravail::document() const
{
    if (m_doc && !m_enMemoire) {
        const Empreinte e = Empreinte::de(m_chemin);
        if (e.disque == m_empreinte.disque && e.noeud == m_empreinte.noeud && e != m_empreinte)
            return nullptr;
    }
    return m_doc.get();
}

void PdfTravail::faireCharger(const QString &chemin, const QString &motDePasse)
{
    m_doc.reset();
    Version v;
    const Etat e = lire(chemin, motDePasse, false, v);
    m_verrouille = e == Verrouille;
    if (e == Verrouille) {
        emit motDePasseRequis(!motDePasse.isEmpty());
    } else if (e == Absent) {
        emit echec(tr("Ce fichier est introuvable."));
    } else if (e != Lu) {
        emit echec(tr("Ce fichier n'est pas un PDF lisible."));
    } else if (v.infos.nbPages() < 1) {
        emit echec(tr("Ce PDF ne contient aucune page."));
    } else {
        const PdfInfos infos = v.infos;
        adopter(std::move(v), chemin, motDePasse);
        emit charge(infos);
    }
}

void PdfTravail::faireRecharger(const QString &chemin, bool force)
{
    if (!m_doc) { // rien n'avait pu être lu : nouvel essai, sauf si un mot de passe est attendu
        if (!m_verrouille)
            faireCharger(chemin, m_motDePasse);
        return;
    }
    if (!force && Empreinte::de(chemin) == m_empreinte) {
        m_chemin = chemin;
        emit verifie(Lu);
        return;
    }
    Version v;
    // Quelques PDF n'ont jamais eu de marque de fin : relus seulement à la demande.
    Etat e = lire(chemin, m_motDePasse, m_entier || !force, v);
    if (e == Lu && v.infos.nbPages() < 1)
        e = Illisible;
    if (e == Lu && Empreinte::de(chemin) != v.empreinte)
        e = Incomplet; // modifié pendant la lecture : une autre vérification suivra
    if (e == Lu) {
        const PdfInfos infos = v.infos;
        adopter(std::move(v), chemin, m_motDePasse);
        emit recharge(infos);
    }
    emit verifie(e);
}

void PdfTravail::faireRendu(const PdfRendu &d)
{
    auto p = document() ? m_doc->page(d.page) : nullptr;
    if (!p)
        return;
    const double ppp = d.echelle * 72.0;
    QImage image = p->renderToImage(
        ppp, ppp, d.zone.x(), d.zone.y(), d.zone.width(), d.zone.height(), Poppler::Page::Rotation(d.rotation),
        [](const QImage &, const QVariant &) {}, [](const QVariant &) { return false; },
        [](const QVariant &v) { return static_cast<std::atomic_bool *>(v.value<void *>())->load(); },
        QVariant::fromValue(static_cast<void *>(&m_abandon)));
    if (m_abandon)
        return;
    if (d.inverse)
        inverserClarte(image);
    emit renduPret(d, image);
}

void PdfTravail::run()
{
    for (;;) {
        std::function<void()> tache;
        PdfRendu rendu;
        Recherche etape;
        {
            QMutexLocker l(&m_verrou);
            while (!m_fin && m_taches.empty() && m_rendus.empty() && m_recherche.restantes == 0)
                m_reveil.wait(&m_verrou);
            if (m_fin)
                break;
            if (!m_taches.empty()) {
                tache = std::move(m_taches.front());
                m_taches.pop_front();
            } else if (!m_rendus.empty()) {
                rendu = m_rendus.front();
                m_rendus.pop_front();
                m_enCours = rendu;
                m_abandon = false;
            } else {
                const int n = document() ? m_doc->numPages() : 0;
                if (m_recherche.restantes < 0)
                    m_recherche.restantes = n;
                if (n == 0) {
                    m_recherche = {};
                    continue;
                }
                etape = m_recherche;
                m_recherche.page = (m_recherche.page + 1) % n;
                m_recherche.premiere = false;
                --m_recherche.restantes;
            }
        }
        if (tache) {
            tache();
        } else if (rendu.page >= 0) {
            faireRendu(rendu);
            QMutexLocker l(&m_verrou);
            m_enCours = {};
        } else if (etape.restantes > 0) {
            if (auto p = m_doc->page(etape.page)) {
                Poppler::Page::SearchFlags options = Poppler::Page::IgnoreCase | Poppler::Page::IgnoreDiacritics;
                options.setFlag(Poppler::Page::AcrossLines, etape.lignes);
                QVector<QRectF> zones;
                for (const QString &t : std::as_const(etape.termes))
                    zones += p->search(t, options);
                // Entre des lignes très espacées, Poppler ne retrouve pas une expression : au moins ses mots.
                if (etape.lignes && etape.premiere && zones.isEmpty())
                    for (const QString &mot : etape.termes.join(u' ').split(u' '))
                        if (mot.size() > 2)
                            zones += p->search(mot, options);
                if (zones.size() > 1 && etape.lignes) // dans l'ordre de la page
                    std::stable_sort(zones.begin(), zones.end(), [](const QRectF &a, const QRectF &b) { return a.top() < b.top(); });
                if (!zones.isEmpty())
                    emit trouve(etape.numero, etape.page, zones);
            }
            if (etape.restantes == 1)
                emit rechercheFinie(etape.numero);
        }
    }
    m_doc.reset();
}
