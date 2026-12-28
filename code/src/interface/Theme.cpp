#include "Theme.h"
#include "Style.h"
#include "reglages/Fichier.h"
#include <QActionGroup>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QMenu>
#include <QPalette>
#include <QToolTip>

namespace {
const QString FICHIER = QStringLiteral("affichage.json");
const QStringList NOMS{QStringLiteral("ubuntu"), QStringLiteral("claire"), QStringLiteral("sombre")};

// Réglages du bureau, tels qu'Ubuntu les publie pour les applications.
const QString SERVICE = QStringLiteral("org.freedesktop.portal.Desktop"), CHEMIN = QStringLiteral("/org/freedesktop/portal/desktop"),
              REGLAGES = QStringLiteral("org.freedesktop.portal.Settings"), GROUPE = QStringLiteral("org.freedesktop.appearance"),
              CLE = QStringLiteral("color-scheme");

const Couleurs CLAIRES{0xf5f5f5, 0xebebeb, 0xffffff, 0xe4e4e4, 0xe9e9e9, 0x2a2a2a, 0x6d6d6d, 0xdcdcdc, 0xe2e2e2, 0xececec, 0xd0d0d0, 0xd96f0b,
                        0xb65a05, 0x2f6fab, 0x2f7d50, 0x8a6a00, 0xb3372f, 0x7350ad};
const Couleurs SOMBRES{0x262626, 0x262626, 0x1c1c1c, 0x161616, 0x1c1c1c, 0xd6d6d6, 0x979797, 0x363636, 0x383838, 0x303030, 0x454545, 0xf28c28,
                        0xf0a050, 0x5b9bd5, 0x5fae7e, 0xcfae45, 0xe0736b, 0xa98bdc};

QPalette palette(const Couleurs &c)
{
    QPalette p(c.encre, c.choix, c.survol, c.rail, c.trait, c.encre, c.encre, c.fond, c.cote);
    p.setColor(QPalette::Mid, c.vue);
    p.setColor(QPalette::Midlight, c.survol);
    p.setColor(QPalette::Shadow, c.trait);
    p.setColor(QPalette::ButtonText, c.encre);
    p.setColor(QPalette::AlternateBase, c.survol);
    p.setColor(QPalette::Highlight, Style::melange(c.fond, c.accent, 0.45)); // texte sélectionné
    p.setColor(QPalette::HighlightedText, c.encre);
    const bool sombre = c.fond.lightness() < 128;
    p.setColor(QPalette::Link, sombre ? QColor(110, 170, 255) : QColor(0, 0, 255));
    p.setColor(QPalette::LinkVisited, sombre ? QColor(190, 140, 255) : QColor(130, 0, 130));
    p.setColor(QPalette::ToolTipBase, c.choix);
    p.setColor(QPalette::ToolTipText, c.encre);
    p.setColor(QPalette::PlaceholderText, c.doux);
    const QColor eteint = Style::melange(c.encre, c.cote, 0.55);
    for (const auto r : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText, QPalette::HighlightedText})
        p.setColor(QPalette::Disabled, r, eteint);
    p.setColor(QPalette::Disabled, QPalette::Highlight, c.choix);
    p.setColor(QPalette::Disabled, QPalette::Base, c.cote);
    return p;
}

// 1 : sombre, 2 : clair, 0 : sans préférence. La réponse est emballée une ou deux fois.
bool lireSombre(QVariant v)
{
    while (v.canConvert<QDBusVariant>() && v.userType() == qMetaTypeId<QDBusVariant>())
        v = v.value<QDBusVariant>().variant();
    return v.toUInt() == 1;
}
} // namespace

Theme &Theme::instance()
{
    static auto *t = new Theme(QCoreApplication::instance());
    return *t;
}

Theme::Theme(QObject *parent) : QObject(parent) {}

void Theme::demarrer()
{
    const QJsonObject o = Reglages::lire(FICHIER);
    m_reglage = Interface(std::max<qsizetype>(0, NOMS.indexOf(o[u"interface"].toString())));
    m_inversees = o[u"pagesInversees"].toBool();
    m_lisible = o[u"ligneLisible"].toBool();
    m_barreMenu = o[u"barreMenu"].toBool(true);
    m_ubuntuSombre = o[u"ubuntuSombre"].toBool(); // en attendant la réponse du bureau
    interrogerBureau();
    appliquer();
    emit pagesChangees(m_inversees);
    emit ligneLisibleChangee(m_lisible);
    emit barreMenuChangee(m_barreMenu);
}

void Theme::interrogerBureau()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return;
    // Fait connaître QDBusVariant à Qt, qui sinon ne l'apprend qu'à la première
    // réponse reçue, et refuse d'ici là l'abonnement.
    QDBusMetaType::typeToSignature(QMetaType::fromType<QDBusVariant>());
    if (!bus.connect(SERVICE, CHEMIN, REGLAGES, QStringLiteral("SettingChanged"), this, SLOT(bureauChange(QString, QString, QDBusVariant))))
        qWarning("pdfCoffre : les changements de thème d'Ubuntu ne seront pas suivis.");
    QDBusMessage m = QDBusMessage::createMethodCall(SERVICE, CHEMIN, REGLAGES, QStringLiteral("Read"));
    m << GROUPE << CLE;
    // D'ordinaire, la réponse arrive en quelques millisecondes : la première
    // fenêtre a tout de suite les bonnes couleurs. Sinon, on n'attend pas.
    const QDBusMessage r = bus.call(m, QDBus::Block, 300);
    if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
        definirUbuntu(lireSombre(r.arguments().first()));
        return;
    }
    auto *attente = new QDBusPendingCallWatcher(bus.asyncCall(m), this);
    connect(attente, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        const QDBusMessage rep = w->reply();
        if (rep.type() == QDBusMessage::ReplyMessage && !rep.arguments().isEmpty())
            definirUbuntu(lireSombre(rep.arguments().first()));
        w->deleteLater();
    });
}

void Theme::bureauChange(const QString &groupe, const QString &cle, const QDBusVariant &valeur)
{
    if (groupe == GROUPE && cle == CLE)
        definirUbuntu(lireSombre(valeur.variant()));
}

void Theme::definirUbuntu(bool sombre)
{
    if (sombre == m_ubuntuSombre)
        return;
    m_ubuntuSombre = sombre;
    enregistrer();
    appliquer();
}

void Theme::definirInterface(Interface reglage)
{
    if (reglage == m_reglage)
        return;
    m_reglage = reglage;
    enregistrer();
    appliquer();
}

void Theme::definirPagesInversees(bool oui)
{
    if (oui == m_inversees)
        return;
    m_inversees = oui;
    enregistrer();
    emit pagesChangees(oui);
}

void Theme::definirLigneLisible(bool oui)
{
    if (oui == m_lisible)
        return;
    m_lisible = oui;
    enregistrer();
    emit ligneLisibleChangee(oui);
}

void Theme::definirBarreMenu(bool oui)
{
    if (oui == m_barreMenu)
        return;
    m_barreMenu = oui;
    enregistrer();
    emit barreMenuChangee(oui);
}

int Theme::s_papier = 0;
const Couleurs &Theme::couleurs() { return instance().sombre() && !s_papier ? SOMBRES : CLAIRES; }
QPalette Theme::palettePapier() { return palette(CLAIRES); }

void Theme::appliquer()
{
    if (!qobject_cast<Style *>(QApplication::style()))
        QApplication::setStyle(new Style);
    const QPalette p = palette(couleurs());
    if (p != QApplication::palette())
        QApplication::setPalette(p);
    QToolTip::setPalette(p);
}

void Theme::enregistrer() const
{
    Reglages::modifier(FICHIER, [this](QJsonObject &o) {
        o[u"interface"] = NOMS[m_reglage];
        o[u"pagesInversees"] = m_inversees;
        o[u"ligneLisible"] = m_lisible;
        o[u"barreMenu"] = m_barreMenu;
        o[u"ubuntuSombre"] = m_ubuntuSombre;
    });
}

QMenu *Theme::menu(QWidget *parent)
{
    auto *m = new QMenu(parent);
    Theme &t = instance();
    m->addSection(tr("Interface"));
    auto *groupe = new QActionGroup(m);
    for (const auto &[r, texte] : {std::pair{Ubuntu, tr("Comme Ubuntu")}, {Claire, tr("Claire")}, {Sombre, tr("Sombre")}}) {
        auto *a = m->addAction(texte, &t, [&t, r = r] { t.definirInterface(r); });
        a->setCheckable(true);
        a->setData(int(r));
        groupe->addAction(a);
    }
    m->addSeparator();
    auto *barre = m->addAction(tr("Barre de menu\tAlt"), &t, &Theme::definirBarreMenu);
    barre->setCheckable(true);
    m->addSection(tr("Pages des PDF"));
    auto *pages = m->addAction(tr("Inversées\tCtrl+I"), &t, &Theme::definirPagesInversees);
    pages->setCheckable(true);
    m->addSection(tr("Markdown"));
    auto *lisible = m->addAction(tr("Longueur de ligne lisible"), &t, &Theme::definirLigneLisible);
    lisible->setCheckable(true);
    connect(m, &QMenu::aboutToShow, m, [&t, groupe, barre, pages, lisible] {
        for (auto *a : groupe->actions())
            a->setChecked(a->data().toInt() == int(t.reglage()));
        pages->setChecked(t.pagesInversees());
        lisible->setChecked(t.ligneLisible());
        barre->setChecked(t.barreMenu());
    });
    return m;
}
