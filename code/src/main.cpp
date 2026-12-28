#include "interface/Programme.h"
#include "interface/Seance.h"
#include "interface/Theme.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QLibraryInfo>
#include <QTranslator>
#include <QUrl>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("pdfCoffre"));
    QApplication::setApplicationVersion(QStringLiteral(VERSION_APP));
    QGuiApplication::setDesktopFileName(QStringLiteral("pdfcoffre"));

    QTranslator deQt; // ses propres boîtes : imprimer, saisir un texte
    if (deQt.load(QStringLiteral("qtbase_fr"), QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        QApplication::installTranslator(&deQt);

    QCommandLineParser args;
    args.setApplicationDescription(QStringLiteral("Lecteur de PDF organisé en coffres."));
    args.addHelpOption();
    args.addVersionOption();
    args.addPositionalArgument(QStringLiteral("fichiers"), QStringLiteral("PDF ou fichiers markdown à ouvrir."), QStringLiteral("[fichiers...]"));
    args.process(app);
    QStringList fichiers;
    for (const QString &a : args.positionalArguments())
        fichiers << QUrl::fromUserInput(a, QDir::currentPath(), QUrl::AssumeLocalFile).toLocalFile();

    Programme programme;
    if (programme.transmettre(fichiers))
        return 0;
    Seance::instance().demarrer();
    Theme::instance().demarrer();
    Programme::ouvrir(fichiers);
    return app.exec();
}
