// Carga de Vulkan: en la Retroid Pocket 5, con el Turnip de la APK (libvulkan_rp5pr.so) mediante libadrenotools; en las
// demás, o si falla, con el driver de serie. Al arrancar: <datos>/sin_turnip fuerza el de serie y <datos>/con_turnip
// prueba Turnip en otro dispositivo.
#include <adrenotools/driver.h>
#include <dlfcn.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {
const char* const kNames[] = {
#include "nnsdk/nvn/vk_names.inc"
};
constexpr size_t kCount = sizeof kNames / sizeof kNames[0];
bool g_turnip = false;
uint32_t g_recoveries = 0;  // la incrementa el Turnip de la APK (RP5_GPU_RECOVERIES)
}  // namespace

extern "C" __attribute__((visibility("hidden"))) void* nvn_vk_table[kCount];
void* nvn_vk_table[kCount] = {};

namespace nvn {
bool using_turnip() { return g_turnip; }
uint32_t gpu_recoveries() { return __atomic_load_n(&g_recoveries, __ATOMIC_ACQUIRE); }
}  // namespace nvn

namespace {
void missing_vk() {
    printf("[nvn] llamada a una función de Vulkan que el cargador no tiene\n");
    fflush(stdout);
    abort();
}
}  // namespace

// Desde vk(), antes de la primera llamada a Vulkan. No en un constructor: linkernsbypass se prepara en el suyo.
// Que se abra no basta: el hook puede acabar en el driver de serie. Lo confirma set_turnip_active() con el driverID.
namespace nvn {
bool load_vulkan(bool turnip) {
    void* lib = nullptr;
    g_turnip = false;
    if (turnip) {
        const char* data = getenv("NIER_DATA");
        Dl_info info{};
        if (!data || access((std::string(data) + "/sin_turnip").c_str(), F_OK) == 0) return false;
        if (!dladdr(reinterpret_cast<void*>(&missing_vk), &info) || !info.dli_fname) return false;
        std::string dir = info.dli_fname;
        dir.resize(dir.rfind('/') + 1);
        char model[PROP_VALUE_MAX] = {};
        __system_property_get("ro.product.model", model);
        if (strcmp(model, "Retroid Pocket 5") != 0 && access((std::string(data) + "/con_turnip").c_str(), F_OK) != 0) return false;
        const std::string so = "libvulkan_rp5pr.so";
        // El driver cuenta aquí las veces que siguió tras un fallo de la GPU con trabajo perdido (mismo proceso).
        char counter[32];
        snprintf(counter, sizeof counter, "%p", static_cast<void*>(&g_recoveries));
        if (setenv("RP5_GPU_RECOVERIES", counter, 1) != 0) printf("[nvn] sin aviso de recuperaciones de la GPU\n");
        printf("[nvn] Turnip elegido: %s\n", so.c_str());
        if (access((dir + so).c_str(), R_OK) == 0)
            lib = adrenotools_open_libvulkan(RTLD_NOW, ADRENOTOOLS_DRIVER_CUSTOM, nullptr, dir.c_str(), dir.c_str(),
                                             so.c_str(), nullptr, nullptr);
    } else {
        lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    }
    if (!lib || !dlsym(lib, "vkCreateInstance")) {
        printf("[nvn] no se pudo abrir Vulkan (%s)\n", turnip ? "Turnip" : "de serie");
        return false;
    }
    // Turnip solo si está todo: mejor el de serie que abortar a mitad del juego.
    for (size_t k = 0; turnip && k < kCount; k++)
        if (!dlsym(lib, kNames[k])) {
            printf("[nvn] al cargador de Turnip le falta %s\n", kNames[k]);
            return false;
        }
    for (size_t k = 0; k < kCount; k++) {
        void* f = dlsym(lib, kNames[k]);
        nvn_vk_table[k] = f ? f : reinterpret_cast<void*>(&missing_vk);
    }
    return true;
}

void set_turnip_active(bool active) { g_turnip = active; }
}  // namespace nvn
