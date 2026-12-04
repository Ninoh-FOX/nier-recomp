#pragma once
// Lo que el loader le pasa a libnnsdk.so antes de arrancar el juego.

#include <stddef.h>
#include <stdint.h>

#include <atomic>
#include <mutex>

// Mando de la Flip, ya en términos de la Switch: lo escribe el loader con los eventos de Android y lo
// lee nn::hid (modo portátil).
constexpr uint32_t kHudFree = 0, kHudModal = 1, kHudReleasing = 2;

struct NnsdkInput {
    std::atomic<uint64_t> buttons{0};  // bits de nn::hid::NpadButton (A 0, B 1, X 2, Y 3 …)
    std::atomic<int32_t> sticks[4] = {};  // izquierdo x, y; derecho x, y; -32767..32767, y positivo arriba
    // Pulsaciones recientes: siguen contando hasta latched_until_ns (CLOCK_MONOTONIC) aunque ya se hayan
    // soltado, para que un toque más corto que un frame no se pierda entre dos lecturas del juego.
    std::atomic<uint64_t> latched{0};
    std::atomic<int64_t> latched_until_ns{0};
    // La pantalla táctil, para el panel del HUD (nvn/hud.cpp): el último toque de un dedo. Dónde se posó y por dónde va
    // (o dónde se levantó), en píxeles de la ventana: x en los 32 bits bajos, y en los altos. touch_state: 1 posado,
    // 0 levantado, 2 cancelado. touch_serial sube al posarse cada toque nuevo, después de escribir lo demás.
    std::atomic<uint64_t> touch_start{0}, touch_last{0};
    std::atomic<uint32_t> touch_state{0}, touch_serial{0};
    // El gesto de "atrás" del sistema desde el borde derecho de la pantalla (Android se queda con el toque y a la app le
    // llega la tecla BACK): abre o cierra el panel del HUD. En los 32 bits altos, el touch_serial del toque que lo hizo; en
    // los bajos, una cuenta que sube con cada gesto.
    std::atomic<uint64_t> hud_gesture{0};
    // Vibración: lo que el juego pide al motor (0 parado, 1..255), de nn::hid (hid.cpp) al hilo del vibrador del loader.
    // rumble_serial sube con cada cambio, después de escribirlo, y es el futex en el que espera ese hilo.
    std::atomic<uint32_t> rumble{0}, rumble_serial{0};
    // La pantalla de logros del HUD (nvn/hud_logros.cpp) tiene el mando: nn::hid da al juego botones y sticks en reposo
    // (sin las pulsaciones retenidas en latched) mientras no sea kHudFree. kHudModal lo pone el HUD al abrirla; al cerrarla
    // (el HUD, o el loader al irse a segundo plano o perder la ventana) pasa a kHudReleasing, y nn::hid la deja en
    // kHudFree cuando no queda nada pulsado (sin depender de que se presente otro frame).
    std::atomic<uint32_t> hud_captures{0};
    // La tecla BACK de Android con la pantalla de logros abierta: el loader no la usa para cerrar la app y sube esta
    // cuenta; el HUD cierra la pantalla. hud_cancel: el loader pide al HUD que la dé por cerrada (segundo plano, ventana).
    std::atomic<uint32_t> hud_back{0}, hud_cancel{0};
    // Con hud_mutex: el loader dice si la pantalla de logros puede abrirse (en primer plano y con ventana) y, al quitarlo,
    // cancela la captura; el HUD solo la toma (kHudModal) con el candado y hud_allowed. Así no queda capturado el mando
    // por un frame que se presentaba justo al irse a segundo plano.
    std::mutex hud_mutex;
    std::atomic<bool> hud_allowed{true};  // se escribe con hud_mutex; nnsdk_logros_sonido lo lee sin él
};

// La ventana de Android: se destruye al irse la app a segundo plano (o al apagar la pantalla) y llega otra al volver.
// La escribe el loader (APP_CMD_TERM_WINDOW / INIT_WINDOW, serial + 1 en cada cambio); el presentador (window.cpp)
// deja de usar la vieja, crea la superficie y el swapchain en la nueva y apunta en done el serial que ya atendió.
struct NnsdkWindow {
    // window cambia bajo window_lock; quien la vaya a usar toma su referencia (ANativeWindow_acquire) bajo ese mismo
    // candado: así no la destruye un TERM_WINDOW entre leerla y adquirirla.
    std::mutex window_lock;
    std::atomic<void*> window{nullptr};
    std::atomic<uint32_t> serial{0}, done{0};
    std::atomic<bool> background{false};  // actividad en pausa (HOME, otra app): sin sonido
    std::atomic<bool> frozen{false};      // el hilo que presenta está parado en segundo plano (ventana ya soltada)
    std::atomic<bool> save_pending{false};  // hay cambios de partida sin Commit (solo informativo: no congelar)
    // ¿Se puede cerrar ya? true: no hay transacción abierta y, desde ahora, no se admite ninguna más (fs.cpp).
    std::atomic<bool (*)()> try_close{nullptr};
    std::atomic<bool> closing{false};     // la actividad se cierra: nadie debe quedarse congelado
    std::atomic<bool> gpu_failed{false};  // la GPU ha fallado (gpu_fatal): cerrar cuando no haya una partida a medias
    std::atomic<bool> gpu_stopped{false};  // ...y el hilo que presenta ya no usa la ventana
};

struct NnsdkHost {
    // El juego exporta su propio allocator: lo que libnnsdk le devuelva y él libere va por aquí.
    void* (*game_malloc)(size_t);
    void (*game_free)(void*);
    void* (*game_new)(size_t);    // operator new del juego (_Znwm)
    void (*game_delete)(void*);   // operator delete del juego (_ZdlPv)
    // Se llama al principio de cada hilo que crea nn::os.
    void (*thread_start)();
    // Stub con nombre que registra sus llamadas y devuelve ret (funciones NVN sin implementar).
    void* (*make_stub)(const char* name, uint64_t ret);
    // ANativeWindow* de la APK; nullptr si se corre desde la terminal.
    void* native_window;
    // Estado del mando (nullptr en la terminal: no hay mando conectado).
    NnsdkInput* input;
    // La ventana actual (nullptr en la terminal: la de native_window no cambia).
    NnsdkWindow* window_state;
    // Dónde está main en memoria (para leer el estado del menú de pausa y el idioma: nnsdk/logros.h).
    uintptr_t main_base;
    // DEPURACIÓN: el próximo acceso a la página de addr se registra (pc, lr, backtrace) y se deja pasar.
    void (*watch_writes)(uint64_t addr);
};

extern "C" void nnsdk_attach(const NnsdkHost* host);
