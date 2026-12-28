#include "PdfExtrait.h"
#include <QFile>
#include <qpdf/Buffer.hh>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFWriter.hh>
#include <exception>

namespace {
void ouvrir(QPDF &pdf, const QString &chemin, const QString &motDePasse)
{
    pdf.setSuppressWarnings(true);
    pdf.processFile(QFile::encodeName(chemin).constData(), motDePasse.toUtf8().constData());
}

QByteArray ecrire(QPDF &pdf)
{
    QPDFWriter w(pdf);
    w.setOutputMemory();
    w.setPreserveEncryption(false);
    w.write();
    const auto b = w.getBufferSharedPointer();
    return QByteArray(reinterpret_cast<const char *>(b->getBuffer()), qsizetype(b->getSize()));
}
} // namespace

bool PdfExtrait::protege(const QString &chemin)
{
    try {
        QPDF pdf;
        ouvrir(pdf, chemin, {});
        return pdf.isEncrypted();
    } catch (const std::exception &) {
        return true; // il faut un mot de passe
    }
}

std::optional<QByteArray> PdfExtrait::extraire(const QString &chemin, const QString &motDePasse, const QVector<int> &pages)
{
    try {
        QPDF source;
        ouvrir(source, chemin, motDePasse);
        if (pages.isEmpty())
            return ecrire(source);
        const auto toutes = QPDFPageDocumentHelper(source).getAllPages();
        QPDF extrait;
        extrait.emptyPDF();
        QPDFPageDocumentHelper la(extrait);
        for (const int p : pages)
            if (p >= 0 && p < int(toutes.size()))
                la.addPage(toutes[size_t(p)], false);
        if (la.getAllPages().empty())
            return {};
        return ecrire(extrait);
    } catch (const std::exception &) {
        return {};
    }
}
