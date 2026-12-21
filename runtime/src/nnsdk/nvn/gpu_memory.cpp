#include "nnsdk/nvn/gpu_memory.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <unistd.h>
#include <iterator>
#include <map>
#include <mutex>
#include <vector>

#include "nnsdk/nvn/nvn.h"
#include "nnsdk/nvn/vk.h"

namespace nvn {
namespace {

constexpr VkDeviceSize kBlockSize = 64ull << 20;
constexpr VkDeviceSize kDedicatedFrom = kBlockSize / 4;  // a partir de aquí, reserva propia

struct Block {
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
    uint32_t type = 0;
    std::map<VkDeviceSize, VkDeviceSize> free;  // inicio -> tamaño de cada hueco libre
    VkDeviceSize used = 0;
};

std::mutex g_mutex;
std::vector<Block> g_blocks;  // un bloque liberado se queda con memory nulo y se reutiliza su hueco en el vector
size_t g_dedicated = 0;

// Último fallo de vkAllocateMemory (ns de steady_clock; 0: ninguno). Durante kPressure después nadie espera: cada
// espera bloquea el hilo de envío, y con la RAM agotada tras un pico (salir del menú de pausa a las horas de juego)
// los reintentos de cada textura sumaban ~160 ms por segundo y el juego quedaba a tirones para siempre.
std::atomic<int64_t> g_last_failure{0};
constexpr int64_t kPressureNs = 2'000'000'000;
constexpr useconds_t kWaitUs = 40'000;
std::atomic<uint64_t> g_freed_bytes{0};  // bytes devueltos en total (gpu_freed_bytes)

int64_t now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
// Una reserva que no se pudo hacer de ninguna forma (no basta con que fallara el bloque de 64 MB y sirviera el de 16).
void mark_failure() { g_last_failure.store(now_ns(), std::memory_order_relaxed); }
bool under_pressure() {
    const int64_t last = g_last_failure.load(std::memory_order_relaxed);
    return last && now_ns() - last < kPressureNs;
}

VkDeviceSize align_up(VkDeviceSize v, VkDeviceSize a) { return a ? (v + a - 1) / a * a : v; }

// Hueco más ajustado de b donde cabe (size, alignment): lo que sobra en él, o false si no cabe en ninguno.
bool best_hole(const Block& b, VkDeviceSize size, VkDeviceSize alignment, VkDeviceSize* start, VkDeviceSize* waste) {
    bool found = false;
    for (const auto& [s, len] : b.free) {
        const VkDeviceSize at = align_up(s, alignment);
        if (at + size > s + len) continue;
        const VkDeviceSize w = len - size;
        if (!found || w < *waste) {
            found = true;
            *start = s;
            *waste = w;
            if (w == 0) break;  // ajuste exacto (sin relleno de alineación ni sobrante)
        }
    }
    return found;
}

// Corta (size, alignment) del hueco que empieza en start; carga el desplazamiento en *offset.
void carve_at(Block& b, VkDeviceSize start, VkDeviceSize size, VkDeviceSize alignment, VkDeviceSize* offset) {
    auto it = b.free.find(start);
    const VkDeviceSize len = it->second;
    const VkDeviceSize at = align_up(start, alignment);
    b.free.erase(it);
    if (at > start) b.free[start] = at - start;
    if (at + size < start + len) b.free[at + size] = start + len - (at + size);
    b.used += size;
    *offset = at;
}

bool carve(Block& b, VkDeviceSize size, VkDeviceSize alignment, VkDeviceSize* offset) {
    VkDeviceSize start = 0, waste = 0;
    if (!best_hole(b, size, alignment, &start, &waste)) return false;
    carve_at(b, start, size, alignment, offset);
    return true;
}

void give_back(Block& b, VkDeviceSize offset, VkDeviceSize size) {
    b.used -= size;
    auto it = b.free.emplace(offset, size).first;
    if (auto next = std::next(it); next != b.free.end() && it->first + it->second == next->first) {
        it->second += next->second;
        b.free.erase(next);
    }
    if (it != b.free.begin()) {
        auto prev = std::prev(it);
        if (prev->first + prev->second == it->first) {
            prev->second += it->second;
            b.free.erase(it);
        }
    }
}

// Un fallo deja constancia de por qué (código de Vulkan y RAM libre del sistema en ese momento).
bool allocate(VkDevice device, const VkMemoryAllocateInfo& ai, VkDeviceMemory* out) {
    VkResult r = vkAllocateMemory(device, &ai, nullptr, out);
    if (r == VK_SUCCESS) return true;
    static std::atomic<uint32_t> logged{0};  // se llama con y sin g_mutex (reservas propias)
    const uint32_t n = logged.fetch_add(1, std::memory_order_relaxed);
    if (n >= 8 && n % 500 != 0) return false;  // sin aviso, ni la lectura de /proc/meminfo: un fallo debe costar poco
    long available_kb = -1;
    if (FILE* f = fopen("/proc/meminfo", "r")) {
        char line[128];
        while (fgets(line, sizeof line, f))
            if (sscanf(line, "MemAvailable: %ld kB", &available_kb) == 1) break;
        fclose(f);
    }
    NVN_LOG("vkAllocateMemory de %llu MB: %s (VkResult %d), RAM disponible %ld MB\n",
            static_cast<unsigned long long>(ai.allocationSize >> 20), r == VK_ERROR_OUT_OF_DEVICE_MEMORY ? "sin memoria de dispositivo"
            : r == VK_ERROR_OUT_OF_HOST_MEMORY ? "sin memoria del host" : "error", r, available_kb / 1024);
    return false;
}

// Con g_mutex: devuelve al driver todos los bloques vacíos (falta RAM: un bloque vacío no la debe retener).
size_t release_empty_locked(VkDevice device) {
    size_t n = 0;
    for (Block& b : g_blocks)
        if (b.memory && b.used == 0) {
            vkFreeMemory(device, b.memory, nullptr);  // sus bytes ya contaron al soltar sus texturas
            b = Block{};
            n++;
        }
    return n;
}

}  // namespace

bool gpu_alloc(const VkMemoryRequirements& req, uint32_t memory_type, GpuAllocation& out, bool may_wait) {
    VkContext* c = vk();
    out = {};
    out.type = memory_type;
    out.size = req.size;
    // Intentos: con espera, 4 (3 esperas de 40 ms entre ellos); sin ella, o con un fallo reciente, uno solo.
    const int attempts = may_wait && !under_pressure() ? 4 : 1;
    if (req.size >= kDedicatedFrom) {
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = memory_type;
        bool ok = false;
        for (int attempt = 0; attempt < attempts && !ok; attempt++) {
            if (attempt) usleep(kWaitUs);
            ok = allocate(c->device, ai, &out.memory);
            if (!ok && !attempt) {  // primer fallo: soltar los bloques vacíos y, si había alguno, probar ya otra vez
                size_t released;
                {
                    std::lock_guard lock(g_mutex);
                    released = release_empty_locked(c->device);
                }
                if (released) ok = allocate(c->device, ai, &out.memory);
            }
        }
        if (!ok) {
            mark_failure();
            out = {};
            return false;
        }
        std::lock_guard lock(g_mutex);
        g_dedicated++;
        return true;
    }
    g_mutex.lock();
    struct Unlock {
        ~Unlock() { g_mutex.unlock(); }
    } unlock;
    // El hueco más ajustado de todos los bloques (antes, el primero que servía): los huecos grandes quedan para las
    // texturas grandes y los bloques que se van vaciando no reciben texturas nuevas sin necesidad. Con g_mutex.
    auto from_blocks = [&] {
        size_t best = g_blocks.size();
        VkDeviceSize best_start = 0, best_waste = 0;
        for (size_t k = 0; k < g_blocks.size(); k++) {
            const Block& b = g_blocks[k];
            if (!b.memory || b.type != memory_type || b.size - b.used < req.size) continue;
            VkDeviceSize start = 0, waste = 0;
            if (best_hole(b, req.size, req.alignment, &start, &waste) && (best == g_blocks.size() || waste < best_waste)) {
                best = k;
                best_start = start;
                best_waste = waste;
                if (!waste) break;
            }
        }
        if (best < g_blocks.size()) {
            Block& b = g_blocks[best];
            carve_at(b, best_start, req.size, req.alignment, &out.offset);
            out.memory = b.memory;
            out.block = static_cast<int>(best);
            return true;
        }
        return false;
    };
    if (from_blocks()) return true;
    Block fresh;
    fresh.type = memory_type;
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.memoryTypeIndex = memory_type;
    // Con poca RAM libre el driver rechaza un bloque grande sin esperar a que Android recupere memoria:
    // se prueba más pequeño y, si tampoco, se espera un poco (el lowmemorykiller cierra apps de fondo).
    const VkDeviceSize sizes[] = {kBlockSize, kBlockSize / 4};
    // Con un fallo reciente se salta el de 64 MB: fallaría también y cada intento puede costar una recuperación síncrona
    // de memoria en el kernel. req.size < kDedicatedFrom = 16 MB, así que el de 16 siempre le vale.
    const bool pressure = under_pressure();
    auto try_sizes = [&] {
        for (VkDeviceSize size : sizes) {
            if (size < req.size) continue;  // un bloque nuevo empieza en 0: cualquier alineación vale
            if (pressure && size == kBlockSize) continue;
            ai.allocationSize = size;
            if (allocate(c->device, ai, &fresh.memory)) return true;
        }
        return false;
    };
    bool ok = false;
    for (int attempt = 0; attempt < attempts && !ok; attempt++) {
        if (attempt) {
            g_mutex.unlock();
            usleep(kWaitUs);
            g_mutex.lock();
            if (from_blocks()) return true;  // otro hilo pudo liberar un hueco mientras se esperaba
        }
        ok = try_sizes();
        // Primer fallo: se devuelven los bloques vacíos (aquí solo pueden ser de otro tipo de memoria: uno vacío del
        // mismo habría servido arriba) y, si había alguno, se prueba otra vez sin esperar.
        if (!ok && !attempt && release_empty_locked(c->device)) ok = try_sizes();
    }
    if (!ok) {
        mark_failure();
        out = {};
        return false;
    }
    fresh.size = ai.allocationSize;
    fresh.free[0] = fresh.size;
    size_t index = g_blocks.size();
    for (size_t k = 0; k < g_blocks.size(); k++)
        if (!g_blocks[k].memory) {
            index = k;
            break;
        }
    if (index == g_blocks.size()) g_blocks.emplace_back();
    g_blocks[index] = std::move(fresh);
    Block& b = g_blocks[index];
    if (!carve(b, req.size, req.alignment, &out.offset)) {  // no pasa: el bloque está vacío
        out = {};
        return false;
    }
    out.memory = b.memory;
    out.block = static_cast<int>(index);
    if (index % 8 == 0) NVN_LOG("memoria de texturas: bloque %zu de %llu MB\n", index, (unsigned long long)(b.size >> 20));
    return true;
}

void gpu_free(GpuAllocation& a, bool counts_as_freed) {
    if (!a.memory) return;
    VkContext* c = vk();
    if (a.block < 0) {
        vkFreeMemory(c->device, a.memory, nullptr);
        std::lock_guard lock(g_mutex);
        g_dedicated--;
    } else {
        std::lock_guard lock(g_mutex);
        Block& b = g_blocks[a.block];
        give_back(b, a.offset, a.size);
        // Un bloque vacío se devuelve al driver si queda otro del mismo tipo con hueco, o siempre si falta RAM.
        if (b.used == 0) {
            size_t others = 0;
            for (const Block& o : g_blocks) others += o.memory && o.type == b.type && &o != &b;
            if (others || under_pressure()) {
                vkFreeMemory(c->device, b.memory, nullptr);  // sus bytes ya contaron al soltar sus texturas
                b = Block{};
            }
        }
    }
    // Después de devolverla: quien vea subir el contador encuentra la memoria ya disponible.
    if (counts_as_freed) g_freed_bytes.fetch_add(a.size, std::memory_order_release);
    a = {};
}

uint64_t gpu_freed_bytes() { return g_freed_bytes.load(std::memory_order_acquire); }

void gpu_memory_stats(size_t* blocks, size_t* dedicated, VkDeviceSize* block_bytes, VkDeviceSize* used_bytes) {
    std::lock_guard lock(g_mutex);
    size_t n = 0;
    VkDeviceSize bytes = 0, used = 0;
    for (const Block& b : g_blocks)
        if (b.memory) n++, bytes += b.size, used += b.used;
    *blocks = n;
    *dedicated = g_dedicated;
    *block_bytes = bytes;
    if (used_bytes) *used_bytes = used;
}

}  // namespace nvn
