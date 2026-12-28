#pragma once
#include <QCoreApplication>
#include <QPointer>
#include <QThreadPool>

// Travaille hors du fil de l'interface, puis rend le résultat à « suite », dans
// ce fil, si l'objet existe encore.
template <class Objet, class Travail, class Suite> void enFond(Objet *o, Travail travail, Suite suite)
{
    QThreadPool::globalInstance()->start([garde = QPointer<Objet>(o), travail, suite] {
        const auto r = travail();
        if (auto *app = QCoreApplication::instance())
            QMetaObject::invokeMethod(app, [garde, suite, r] {
                if (garde)
                    suite(r);
            }, Qt::QueuedConnection);
    });
}
