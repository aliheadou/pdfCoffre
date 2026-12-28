#include "Teintes.h"
#include <algorithm>

namespace {
QRgb inverser(QRgb p)
{
    int r = qRed(p), v = qGreen(p), b = qBlue(p);
    const int haut = std::max({r, v, b}), bas = std::min({r, v, b});
    if (haut == bas) // gris : presque toute une page de texte
        return qRgb(255 - r, 255 - r, 255 - r);
    // Même ajout aux trois couleurs : seule la clarté change, pas la teinte.
    const int d = 255 - haut - bas;
    r += d;
    v += d;
    b += d;
    // Clarté perçue : on fait la moitié du chemin vers celle qui serait l'inverse
    // exact, en mélangeant du blanc ou du noir (ce qui garde aussi la teinte).
    const auto percue = [](int x, int y, int z) { return (299 * x + 587 * y + 114 * z) / 1000; };
    const int voulue = 255 - percue(qRed(p), qGreen(p), qBlue(p)), obtenue = percue(r, v, b);
    if (voulue > obtenue) {
        const int t = 128 * (voulue - obtenue) / (255 - obtenue); // sur 256
        r += (255 - r) * t / 256;
        v += (255 - v) * t / 256;
        b += (255 - b) * t / 256;
    } else if (voulue < obtenue) {
        const int t = 256 - 128 * (obtenue - voulue) / obtenue;
        r = r * t / 256;
        v = v * t / 256;
        b = b * t / 256;
    }
    return qRgb(r, v, b);
}
} // namespace

void inverserClarte(QImage &image)
{
    if (image.isNull())
        return;
    if (image.format() != QImage::Format_RGB32)
        image = std::move(image).convertToFormat(QImage::Format_RGB32);
    // Les pixels voisins sont souvent identiques : on garde le dernier résultat.
    QRgb avant = 0xffffffff, apres = inverser(avant);
    for (int y = 0; y < image.height(); ++y) {
        auto *l = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (l[x] != avant) {
                avant = l[x];
                apres = inverser(avant);
            }
            l[x] = apres;
        }
    }
}
