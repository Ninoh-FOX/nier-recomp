#pragma once
// Títulos e iconos de los logros, leídos de la copia del juego de quien juega (nada de eso va en el repositorio ni en
// la APK): romfs/data009.cpk (CPK de CRI) contiene
//   ui/ui_core_2<sufijo>.dat -> messcore_2.mcd (y ui/ui_core<sufijo>.dat -> messcore.mcd, salvo en chino):
//                              CORE_ACHIEVEMENT_HELP_NN = "<etiqueta>\n<título>" (NN = id + 1; el título puede ir en
//                              varias líneas; los CORE_ACHIEVEMENT_NAME_NN son solo "Logro NN")
//   misctex/misctex_trophy_NN.dtt -> .wtp con un icono de 256x256 en ASTC 6x6 block-linear (NN = id + 1; 99 = bloqueado)
// main+0x658800 hace esa misma cuenta (texto 5000+NN, logro NN-1, icono trophy_NN).

#include <cstdint>
#include <string>
#include <vector>

namespace logros {

constexpr int kCount = 47;          // ids 0..46 (main+0x858900: id <= 0x2e)
constexpr int kLanguages = 11;      // en el orden del menú del juego
constexpr uint32_t kIconSize = 256;

// Sufijo de los ficheros de texto de cada idioma del menú (0 japonés … 10 coreano).
const char* language_suffix(int language);

// Los 47 títulos (UTF-8) en ese idioma; vacío el que falte. false si no se pudo leer nada.
bool load_titles(const std::string& romfs, int language, std::vector<std::string>* titles, std::string* error);

// Las palabras de la leyenda de botones del juego en ese idioma: words[0] «Seleccionar», [1] «Confirmar», [2] «Atrás».
bool load_button_help(const std::string& romfs, int language, std::string words[3], std::string* error);

// Descripción del logro id (0..46) en ese idioma, UTF-8; no está en los ficheros del juego: la trae el port
// (logros_descripciones.cpp). "" si el idioma o el id no valen.
const char* description(int language, int id);

// Icono NN (1..47, o 99 el de bloqueado) en RGBA8, kIconSize x kIconSize. false si no se pudo.
bool load_icon(const std::string& romfs, int number, std::vector<uint8_t>* rgba, std::string* error);

}  // namespace logros
