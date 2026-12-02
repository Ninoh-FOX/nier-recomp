// Logros: el juego pide cada desbloqueo a main+0x9a7e48(gestor x0, usuario w1 0..3, logro w2 0..46), que llama a un
// backend de plataforma ([[gestor]+0x50], vtable +0x28 ¿listo? y +0x18 desbloquear) y devuelve su w0; en la Switch no
// hace nada y devuelve 0 (diag114: «Vestigios de prosperidad», id 1, desde un script al llegar a la zona). Llegan ahí
// el envoltorio directo main+0x858800 (32 llamadores, entre ellos el comando de script HapMisc::unlockAchievement) y los
// logros de progreso de main+0x858b60 (contadores de la partida que, al llegar a su umbral, desbloquean).
//
// El gancho ejecuta la función original entera (sus cuatro primeras instrucciones en un trampolín, luego entrada+16) y
// devuelve lo mismo, con el mismo errno: el juego no nota nada. Después avisa a libnnsdk (nnsdk_logro: un CAS y un
// anillo, sin bloquear ni escribir nada desde el hilo del juego, que puede tener el candado de 0x858800).
#include "loader/logros.h"

#include <sys/mman.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "loader/imports.h"

namespace {

constexpr uint64_t kUnlock = 0x9a7e48;
constexpr uint32_t kProlog[4] = {0xa9bd7bfd, 0xa90157f6, 0x910003fd, 0xa9024ff4};  // stp; stp; mov x29, sp; stp

using Unlock = uint32_t (*)(void*, uint32_t, uint32_t);
using Notify = void (*)(uint32_t, uint32_t);
Unlock g_original = nullptr;
Notify g_notify = nullptr;

// x16 queda libre a la entrada de una función (IP0, AAPCS64).
void put_abs_jump(uint32_t* at, uint64_t target) {
    at[0] = 0x58000050;  // ldr x16, #8
    at[1] = 0xd61f0200;  // br x16
    memcpy(at + 2, &target, 8);
}

extern "C" uint32_t nier_logro_unlock(void* mgr, uint32_t user, uint32_t id) {
    const uint32_t r = g_original(mgr, user, id);
    const int saved = errno;
    g_notify(user, id);
    errno = saved;
    return r;
}

}  // namespace

bool install_achievement_hook(Module& mod, const std::string& build_id_hex) {
    if (build_id_hex.rfind("992787e2", 0) != 0) {
        printf("[logros] sin logros: build id %s (solo 1.0.2)\n", build_id_hex.c_str());
        return false;
    }
    auto* entry = reinterpret_cast<uint32_t*>(mod.base + kUnlock);
    if (memcmp(entry, kProlog, 16) != 0) {
        printf("[logros] sin logros: la entrada de main+0x%lx no es la de 1.0.2\n", static_cast<unsigned long>(kUnlock));
        return false;
    }
    g_notify = reinterpret_cast<Notify>(nnsdk_symbol("nnsdk_logro"));
    if (!g_notify) {
        printf("[logros] sin logros: libnnsdk no tiene nnsdk_logro\n");
        return false;
    }
    void* mem = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) {
        printf("[logros] sin logros: mmap %s\n", strerror(errno));
        return false;
    }
    auto* t = static_cast<uint32_t*>(mem);
    memcpy(t, kProlog, 16);  // no dependen del PC
    put_abs_jump(t + 4, mod.addr(kUnlock + 16));
    if (mprotect(mem, 4096, PROT_READ | PROT_EXEC) != 0) {
        printf("[logros] sin logros: mprotect %s\n", strerror(errno));
        munmap(mem, 4096);
        return false;
    }
    __builtin___clear_cache(static_cast<char*>(mem), static_cast<char*>(mem) + 4096);
    g_original = reinterpret_cast<Unlock>(t);
    // El text sigue RW hasta protect(), que limpia la caché de instrucciones.
    put_abs_jump(entry, reinterpret_cast<uint64_t>(&nier_logro_unlock));
    printf("[logros] gancho de desbloqueo instalado\n");
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Sonidos del menú en la pantalla de logros del HUD. El juego pide sus sonidos de interfaz por nombre a
// main+0x8c7010(nombre, 0) (core_main_cursor, core_main_disicion, core_main_cancel). En el menú de pausa lo hacen
// funciones «botón + sonido» como main+0x846524(obj, jugador, modo) -> 0/1 (mira si se pulsó el botón del cursor y, si
// toca, pide core_main_cursor), que la actualización del menú llama varias veces por frame (diag129: 30-120/s durante
// toda la pausa, también con la pantalla de logros abierta) y siempre desde el hilo que reproduce los sonidos nativos
// del menú (diag128). El HUD no llama a 0x8c7010 desde el hilo que presenta: deja el sonido pedido en libnnsdk
// (nnsdk_logros_sonido) y lo pide aquí, después de la original (que devuelve lo mismo), como mucho uno por llamada y solo
// con el menú de pausa abierto. El prólogo de 0x846524 tiene un tbnz (relativo al PC): se reubica en el trampolín.
namespace {
constexpr uint64_t kCursorCheck = 0x846524, kUiSound = 0x8c7010, kMenuFlag = 0x139c164;
// stp x29, x30, [sp, #-0x10]!; mov x29, sp; ldr w8, [x0, #8]; tbnz w8, #31, 0x8465d0
constexpr uint32_t kCheckProlog[4] = {0xa9bf7bfd, 0x910003fd, 0xb9400808, 0x37f80508};
constexpr uint32_t kSoundProlog[4] = {0xd100c3ff, 0xa9017bfd, 0x910043fd, 0xf90013f3};
struct MenuSound {
    uint64_t name;  // en main
    const char* text;
};
// Los índices son los de logros::Sound (nnsdk/logros.h): 1 cursor, 2 confirmar, 3 cancelar.
constexpr MenuSound kSounds[4] = {{0, nullptr}, {0xfbae78, "core_main_cursor"}, {0xfcc3c1, "core_main_disicion"},
                                  {0xfdd312, "core_main_cancel"}};
using CursorCheck = uint32_t (*)(void*, uint32_t, uint32_t);
using UiSound = void (*)(const char*, uint32_t);
using TakeSound = int (*)();
CursorCheck g_cursor_check = nullptr;
UiSound g_ui_sound = nullptr;
TakeSound g_take_sound = nullptr;
const char* g_sound_names[4] = {};
const volatile uint32_t* g_menu_flag = nullptr;

extern "C" uint32_t nier_logros_cursor_check(void* obj, uint32_t player, uint32_t mode) {
    const uint32_t r = g_cursor_check(obj, player, mode);
    const int saved = errno;
    if (*g_menu_flag == 1) {
        const int sound = g_take_sound();
        if (sound > 0 && sound < 4) g_ui_sound(g_sound_names[sound], 0);
    }
    errno = saved;
    return r;
}
}  // namespace

bool install_menu_sound_hook(Module& mod) {
    auto* entry = reinterpret_cast<uint32_t*>(mod.base + kCursorCheck);
    if (memcmp(entry, kCheckProlog, 16) != 0 || memcmp(mod.base + kUiSound, kSoundProlog, 16) != 0) {
        printf("[logros] sin sonidos: las funciones del menú no son las de 1.0.2\n");
        return false;
    }
    for (int k = 1; k < 4; k++) {
        g_sound_names[k] = reinterpret_cast<const char*>(mod.base + kSounds[k].name);
        if (memcmp(g_sound_names[k], kSounds[k].text, strlen(kSounds[k].text) + 1) != 0) {
            printf("[logros] sin sonidos: no está %s\n", kSounds[k].text);
            return false;
        }
    }
    g_take_sound = reinterpret_cast<TakeSound>(nnsdk_symbol("nnsdk_logros_sonido"));
    if (!g_take_sound) {
        printf("[logros] sin sonidos: libnnsdk no tiene nnsdk_logros_sonido\n");
        return false;
    }
    g_ui_sound = reinterpret_cast<UiSound>(mod.addr(kUiSound));
    g_menu_flag = reinterpret_cast<const volatile uint32_t*>(mod.base + kMenuFlag);
    void* mem = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) {
        printf("[logros] sin sonidos: mmap %s\n", strerror(errno));
        return false;
    }
    // t[0..3]: el prólogo, con el tbnz apuntando a t[8]; t[4..7]: salto a entrada+16; t[8..11]: salto al destino del tbnz.
    auto* t = static_cast<uint32_t*>(mem);
    memcpy(t, kCheckProlog, 16);
    put_abs_jump(t + 4, mod.addr(kCursorCheck + 16));
    const uint32_t tbnz = kCheckProlog[3];
    const int64_t disp = (int64_t(tbnz >> 5 & 0x3fff) << 50) >> 48;  // imm14 * 4, con signo
    put_abs_jump(t + 8, mod.addr(kCursorCheck + 12) + disp);
    t[3] = (tbnz & ~(0x3fffu << 5)) | (5u << 5);  // de t+12 a t+32
    if (mprotect(mem, 4096, PROT_READ | PROT_EXEC) != 0) {
        printf("[logros] sin sonidos: mprotect %s\n", strerror(errno));
        munmap(mem, 4096);
        return false;
    }
    __builtin___clear_cache(static_cast<char*>(mem), static_cast<char*>(mem) + 4096);
    g_cursor_check = reinterpret_cast<CursorCheck>(t);
    put_abs_jump(entry, reinterpret_cast<uint64_t>(&nier_logros_cursor_check));
    printf("[logros] sonidos del menú enganchados\n");
    return true;
}
