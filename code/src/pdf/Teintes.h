#pragma once
#include <QImage>

// Inverse le clair et le sombre en gardant les teintes : le blanc devient noir,
// un rouge reste rouge. Un bleu foncé est éclairci et un jaune vif assombri,
// pour rester lisibles sur fond noir.
void inverserClarte(QImage &image);
