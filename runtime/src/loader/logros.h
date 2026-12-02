#pragma once
// Logros del juego: gancho sobre la función de desbloqueo de main 1.0.2 (ver nnsdk/logros.h).

#include <string>

#include "loader/nso.h"

// Antes de protect(): con el text aún escribible. Valida build id y los 16 bytes de la entrada. Sin gancho, sin logros.
bool install_achievement_hook(Module& mod, const std::string& build_id_hex);

// Sonidos del menú en la pantalla de logros (ver logros.cpp). Después de install_achievement_hook.
bool install_menu_sound_hook(Module& mod);
