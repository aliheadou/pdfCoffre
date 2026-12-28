cmake_minimum_required(VERSION 3.22)
project(pdfCoffre VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Svg Network DBus)
find_package(PkgConfig REQUIRED)
pkg_check_modules(POPPLER REQUIRED IMPORTED_TARGET poppler-qt6)
pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb)
pkg_check_modules(MD4C REQUIRED IMPORTED_TARGET md4c)

add_subdirectory(tiers/microtex)

add_library(coeur STATIC
  src/pdf/PdfTypes.h
  src/pdf/PdfTravail.h src/pdf/PdfTravail.cpp
  src/pdf/Liens.h src/pdf/Liens.cpp
  src/pdf/PdfVue.h src/pdf/PdfVue.cpp
  src/pdf/Guetteur.h src/pdf/Guetteur.cpp
  src/pdf/Teintes.h src/pdf/Teintes.cpp
  src/pdf/Vignettes.h src/pdf/Vignettes.cpp
  src/markdown/DocumentMd.h src/markdown/DocumentMd.cpp
  src/markdown/LiensMd.h src/markdown/LiensMd.cpp
  src/markdown/Equation.h src/markdown/Equation.cpp
  src/markdown/MdVue.h src/markdown/MdVue.cpp
  src/coffre/Coffre.h src/coffre/Coffre.cpp
  src/coffre/Explorateur.h src/coffre/Explorateur.cpp
  src/coffre/Veilleur.h src/coffre/Veilleur.cpp
  src/reglages/Fichier.h src/reglages/Fichier.cpp
  src/reglages/Lecture.h src/reglages/Lecture.cpp
  src/reglages/Session.h src/reglages/Session.cpp
  src/interface/Icones.h src/interface/Icones.cpp
  src/interface/Style.h src/interface/Style.cpp
  src/interface/Bande.h
  src/interface/Fiches.h src/interface/Fiches.cpp
  src/interface/ListeArbre.h src/interface/ListeArbre.cpp
  src/interface/Onglets.h src/interface/Onglets.cpp
  src/interface/Theme.h src/interface/Theme.cpp
  src/interface/Arborescence.h src/interface/Arborescence.cpp
  src/interface/EditeurCoffre.h src/interface/EditeurCoffre.cpp
  src/interface/BarreRecherche.h src/interface/BarreRecherche.cpp
  src/interface/PanneauPdf.h src/interface/PanneauPdf.cpp
  src/interface/Onglet.h src/interface/Onglet.cpp
  src/interface/OngletMarkdown.h src/interface/OngletMarkdown.cpp
  src/interface/OngletPdf.h src/interface/OngletPdf.cpp
  src/interface/Accueil.h src/interface/Accueil.cpp
  src/interface/Seance.h src/interface/Seance.cpp
  src/interface/Programme.h src/interface/Programme.cpp
  src/interface/Fenetre.h src/interface/Fenetre.cpp)
target_include_directories(coeur PUBLIC src)
target_compile_options(coeur PRIVATE -Wall -Wextra)
target_link_libraries(coeur PUBLIC Qt6::Widgets Qt6::Svg Qt6::Network Qt6::DBus PkgConfig::POPPLER PkgConfig::XCB PkgConfig::MD4C microtex)

add_executable(pdfcoffre src/main.cpp)
target_compile_definitions(pdfcoffre PRIVATE VERSION_APP="${PROJECT_VERSION}")
target_link_libraries(pdfcoffre PRIVATE coeur)

include(GNUInstallDirs)
install(TARGETS pdfcoffre RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES packaging/pdfcoffre.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES icons/icone-lecteur-pdf.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps RENAME pdfcoffre.svg)

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
