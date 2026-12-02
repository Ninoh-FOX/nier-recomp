// nn::hid: la Flip es una consola portátil, así que el juego ve un mando en modo portátil
// (NpadIdType Handheld = 0x20, estilo Handheld) con los botones que traduce el loader (host.h).
// Sin conexión, NieR muestra el applet de "conecta un mando" una y otra vez.
//
// Se definen con su nombre mangleado: los tipos BitFlagSet<32, NpadStyleTag> se pasan por valor como
// un uint32 y así no hay que reproducir las plantillas del SDK.

#include <linux/futex.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>

#include "nnsdk/runtime.h"
#include "nnsdk/types.h"

namespace {

constexpr uint32_t kNpadHandheld = 0x20;
constexpr uint32_t kStyleHandheld = 1u << 1;
// Atributos del estado: conectado, con cable, mitad izquierda y derecha conectadas y con cable.
constexpr uint32_t kHandheldAttributes = 0x3F;

// Estado común de todos los estilos (NpadFullKeyState, NpadHandheldState, NpadJoyDualState): 40 bytes.
struct NpadState {
    int64_t sampling_number;
    uint64_t buttons;
    int32_t lx, ly, rx, ry;
    uint32_t attributes;
    uint32_t reserved;
};
static_assert(sizeof(NpadState) == 0x28);

std::atomic<int64_t> g_sampling{0};

void fill_state(NpadState* out, uint32_t id) {
    memset(out, 0, sizeof *out);
    out->sampling_number = ++g_sampling;
    NnsdkInput* in = nnsdk::host().input;
    if (id != kNpadHandheld || !in) return;
    // La pantalla de logros del HUD tiene el mando: el juego lo ve conectado y en reposo. Al cerrarla, sigue así hasta que
    // no quede nada pulsado; entonces se descarta lo retenido (no le llega tarde al juego) y se le devuelve.
    if (uint32_t capture = in->hud_captures.load(std::memory_order_acquire); capture != kHudFree) {
        if (capture == kHudReleasing) {
            bool idle = in->buttons.load() == 0;
            for (const auto& s : in->sticks) idle = idle && s.load() < 9000 && s.load() > -9000;
            if (idle) {
                in->latched.store(0);
                in->hud_captures.compare_exchange_strong(capture, kHudFree, std::memory_order_acq_rel);
            }
        }
        out->attributes = kHandheldAttributes;
        return;
    }
    uint64_t buttons = in->buttons.load();
    if (uint64_t latched = in->latched.load()) {
        timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        if (int64_t{ts.tv_sec} * 1'000'000'000 + ts.tv_nsec < in->latched_until_ns.load())
            buttons |= latched;
        else
            in->latched.fetch_and(~latched);
    }
    out->buttons = buttons;
    static uint64_t last = 0;  // DEPURACIÓN: qué ve el juego cuando cambian los botones
    if (buttons != last) {
        static int logged = 0;
        if (logged++ < 60) printf("[hid] botones 0x%llx\n", static_cast<unsigned long long>(buttons));
        last = buttons;
    }
    out->lx = in->sticks[0], out->ly = in->sticks[1], out->rx = in->sticks[2], out->ry = in->sticks[3];
    out->attributes = kHandheldAttributes;
}

// Amplitud (0..1) y frecuencia (Hz) de las dos bandas de un actuador lineal (el juego la monta en main+0x9885ec).
struct VibrationValue {
    float amplitude_low, frequency_low, amplitude_high, frequency_high;
};
static_assert(sizeof(VibrationValue) == 0x10);
std::mutex g_vibration_m;
VibrationValue g_actuators[2] = {};  // izquierdo y derecho del portátil

// La consola tiene un solo motor para los dos actuadores: va con el que más pida, sumando sus dos bandas (hasta 1). La
// fuerza va de 121 a 255 con la raíz: en el primer rayo el juego pide 0,1-0,2 y con 80-112 el motor de la RP5 se movía
// (acelerómetro: 0,15-0,40 frente a 1,23 a tope) pero no se notaba en las manos. En 16 niveles: cada cambio es una
// vibración nueva de Android. Con g_vibration_m.
void drive_motor() {
    static_assert(sizeof(std::atomic<uint32_t>) == sizeof(uint32_t));
    NnsdkInput* in = nnsdk::host().input;
    if (!in) return;
    auto unit = [](float a) { return a > 0.0f ? (a < 1.0f ? a : 1.0f) : 0.0f; };  // un NaN cuenta como 0
    float s = 0.0f;
    for (const VibrationValue& v : g_actuators)
        s = std::fmax(s, std::fmin(1.0f, unit(v.amplitude_low) + unit(v.amplitude_high)));
    const uint32_t level = s > 0.0f ? static_cast<uint32_t>(std::lround(std::ceil(std::sqrt(s) * 16.0f))) : 0;
    const uint32_t amplitude = level ? (112 + level * 9 > 255 ? 255 : 112 + level * 9) : 0;
    if (in->rumble.exchange(amplitude) == amplitude) return;
    in->rumble_serial.fetch_add(1);
    syscall(SYS_futex, reinterpret_cast<uint32_t*>(&in->rumble_serial), FUTEX_WAKE_PRIVATE, 1, nullptr, nullptr, 0);
}

}  // namespace

extern "C" {

void _ZN2nn3hid14InitializeNpadEv() {}
void _ZN2nn3hid21InitializeTouchScreenEv() {}
void _ZN2nn3hid22SetSupportedNpadIdTypeEPKjm(const uint32_t*, size_t) {}
void _ZN2nn3hid24SetSupportedNpadStyleSetENS_4util10BitFlagSetILi32ENS0_12NpadStyleTagEEE(uint32_t) {}
void _ZN2nn3hid18SetNpadJoyHoldTypeENS0_15NpadJoyHoldTypeE(int) {}
void _ZN2nn3hid24ShowControllerStrapGuideEv() {}

// Solo hay mando en el modo portátil.
uint32_t _ZN2nn3hid15GetNpadStyleSetERKj(const uint32_t& id) {
    return id == kNpadHandheld && nnsdk::host().input ? kStyleHandheld : 0;
}

void _ZN2nn3hid12GetNpadStateEPNS0_16NpadFullKeyStateERKj(NpadState* out, const uint32_t& id) { fill_state(out, id); }
void _ZN2nn3hid12GetNpadStateEPNS0_17NpadHandheldStateERKj(NpadState* out, const uint32_t& id) { fill_state(out, id); }
void _ZN2nn3hid12GetNpadStateEPNS0_16NpadJoyDualStateERKj(NpadState* out, const uint32_t& id) { fill_state(out, id); }

// Applet de selección de mando: el portátil ya está conectado como jugador 1.
struct ControllerSupportResultInfo {
    int8_t player_count;
    char pad[3];
    uint32_t selected_id;
};
nn::Result _ZN2nn3hid21ShowControllerSupportEPNS0_27ControllerSupportResultInfoERKNS0_20ControllerSupportArgE(
    ControllerSupportResultInfo* out, const void*) {
    if (out) {
        out->player_count = 1;
        out->selected_id = kNpadHandheld;
    }
    return nn::ResultSuccess;
}
void _ZN2nn3hid20ControllerSupportArg10SetDefaultEv(void*) {}

// Táctil: sin toques (cabecera de TouchScreenState<1>: muestra y número de toques).
void _ZN2nn3hid19GetTouchScreenStateILm1EEEvPNS0_16TouchScreenStateIXT_EEE(int64_t* out) {
    out[0] = g_sampling.load();
    out[1] = 0;
}

// Vibración (drive_motor) y sensores de movimiento (presentes pero inertes).
int _ZN2nn3hid25GetVibrationDeviceHandlesEPNS0_21VibrationDeviceHandleEiRKjNS_4util10BitFlagSetILi32ENS0_12NpadStyleTagEEE(
    uint32_t* handles, int count, const uint32_t& id, uint32_t) {
    int n = count < 2 ? count : 2;
    for (int k = 0; k < n; k++) handles[k] = (id & 0xFF) << 8 | k;
    return n;
}
void _ZN2nn3hid22GetVibrationDeviceInfoEPNS0_19VibrationDeviceInfoERKNS0_21VibrationDeviceHandleE(uint32_t* info,
                                                                                                   const uint32_t& handle) {
    info[0] = 1;  // actuador lineal
    info[1] = handle & 1;  // izquierda / derecha
}
void _ZN2nn3hid25InitializeVibrationDeviceERKNS0_21VibrationDeviceHandleE(const uint32_t&) {}
// El valor dura hasta el siguiente. El juego ya recorta las amplitudes a 0..1 (main+0x9885a4) y para con amplitud 0 a
// 160/320 Hz (main+0x9866ec). Solo cuenta el mando portátil, el único conectado.
void _ZN2nn3hid18SendVibrationValueERKNS0_21VibrationDeviceHandleERKNS0_14VibrationValueE(const uint32_t& handle,
                                                                                         const VibrationValue& value) {
    const uint32_t index = handle & 0xFF;
    if ((handle >> 8 & 0xFF) != kNpadHandheld || index >= 2) return;
    std::lock_guard<std::mutex> lock(g_vibration_m);
    g_actuators[index] = value;
    drive_motor();
}

int _ZN2nn3hid23GetSixAxisSensorHandlesEPNS0_19SixAxisSensorHandleEiRKjNS_4util10BitFlagSetILi32ENS0_12NpadStyleTagEEE(
    uint32_t* handles, int count, const uint32_t& id, uint32_t) {
    int n = count < 2 ? count : 2;
    for (int k = 0; k < n; k++) handles[k] = (id & 0xFF) << 8 | k;
    return n;
}
void _ZN2nn3hid18StartSixAxisSensorERKNS0_19SixAxisSensorHandleE(const uint32_t&) {}
// Solo la cabecera (delta y número de muestra) y la aceleración: el resto del struct se deja como está.
void _ZN2nn3hid21GetSixAxisSensorStateEPNS0_18SixAxisSensorStateERKNS0_19SixAxisSensorHandleE(uint8_t* out, const uint32_t&) {
    memset(out, 0, 28);
    int64_t sampling = g_sampling.load();
    memcpy(out + 8, &sampling, sizeof sampling);
}
bool _ZN2nn3hid21IsSixAxisSensorAtRestERKNS0_19SixAxisSensorHandleE(const uint32_t&) { return true; }

}  // extern "C"
