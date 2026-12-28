# MicroTeX : dessine les équations LaTeX. Voir LISEZMOI.md.
file(GLOB_RECURSE sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
add_library(microtex STATIC ${sources} latex.qrc)
set_target_properties(microtex PROPERTIES AUTOMOC OFF AUTORCC ON)
target_include_directories(microtex SYSTEM PUBLIC src)
target_compile_options(microtex PRIVATE -w) # code venu d'ailleurs
target_link_libraries(microtex PUBLIC Qt6::Gui)
