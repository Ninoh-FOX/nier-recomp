#pragma once
// Logros locales del port. El juego (main 1.0.2) conserva el sistema de logros de las otras consolas: pide cada
// desbloqueo a main+0x9a7e48(gestor, usuario, id 0..46), cuyo backend en la Switch no hace nada (devuelve 0). El loader
// engancha esa función (loader/logros.cpp: llama siempre a la original y devuelve lo mismo) y avisa aquí con
// nnsdk_logro(). Aquí se apunta la primera vez de cada id con su hora, se guarda en <datos>/logros.bin y se encola un
// aviso para el HUD (nvn/hud_logros.cpp). Un solo catálogo para toda la instalación (los 4 usuarios del juego lo comparten).
//
// Además, un hilo lee cada 100 ms dos cosas del juego con process_vm_readv (no puede fallar con un SIGSEGV):
//  - main+0x139c164: 1 con el menú de pausa abierto (lo escribe main+0x573fd4).
//  - el idioma de los textos: main+0x1287e90, que solo se acepta si coincide con main+0x1916804; se pasa del orden del
//    juego (el de su tabla de sufijos) al del port (0 japonés … 10 coreano, el del menú): ver from_game_language.

#include <atomic>
#include <cstdint>

namespace logros {

constexpr int kIds = 47;

// Hora (unix, s) de cada logro conseguido; 0 si no.
int64_t unlocked_at(int id);
int unlocked_count();

// El aviso pendiente más antiguo (id), o -1.
int pop_notice();

// Menú de pausa abierto (según la última lectura); -1 si no se sabe (lectura fallida o aún sin leer).
int pause_menu();
// Idioma de los textos del juego (0..10), o -1 si no se sabe.
int language();

// Sonido del menú para la pantalla de logros: lo reproduce un hilo del juego (loader/logros.cpp) en su próxima
// actualización del menú de pausa. Se queda el último pedido (no se acumulan).
enum Sound { kSoundNone = 0, kSoundCursor = 1, kSoundDecide = 2, kSoundCancel = 3 };
// generation: el NnsdkInput::hud_cancel que el HUD ya validó para esa acción; si ya no es el actual (o la pantalla ya no
// se admite), no se pide. Toma NnsdkInput::hud_mutex un momento.
void request_sound(Sound s, uint32_t generation);

// Arranca la carga del fichero y los hilos (una vez). main_base: dirección de main en memoria (0: sin lecturas).
void start(uintptr_t main_base);

}  // namespace logros

extern "C" {
// Lo llama el gancho del loader tras la función original (no bloquea: CAS y un anillo).
void nnsdk_logro(uint32_t user, uint32_t id);
// Antes de cerrar: espera (hasta timeout_ms) a que lo conseguido esté en el disco. true si lo está.
bool nnsdk_logros_flush(int timeout_ms);
// El sonido pedido (logros::Sound) y lo borra; 0 si no hay. Lo llama el loader desde un hilo del juego.
int nnsdk_logros_sonido();
}
