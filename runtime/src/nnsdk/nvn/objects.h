#pragma once
#include <atomic>
// Objetos NVN inicializados que comparten varios archivos (pools, texturas, samplers, programas,
// ventana). Los objetos del juego son opacos: se asocian por dirección a estos.

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "nnsdk/nvn/gpu_memory.h"
#include "nnsdk/nvn/layout.h"
#include "nnsdk/nvn/nvn.h"
#include "nnsdk/nvn/vk.h"
#include "nvn_shader.h"

namespace nvn {

struct MemoryPool {
    uint8_t* storage = nullptr;  // memoria del juego; también es la "dirección de GPU"
    size_t size = 0;
    int flags = 0;
};

// Estado de un NVNtextureBuilder; vive dentro del builder del juego (≤ 96 bytes).
struct TextureDesc {
    void* device;
    int target, flags, format;
    int width, height, depth, levels, samples;
    int stride;
    void* pool;
    int64_t offset;
};
static_assert(sizeof(TextureDesc) <= 96);

constexpr int kTextureFlagImage = 0x4, kTextureFlagLinear = 0x10;  // (0x1 es DISPLAY: no hace falta aquí)
constexpr int kTarget1D = 0, kTarget2D = 1, kTarget3D = 2, kTarget1DArray = 3, kTarget2DArray = 4,
              kTarget2DMultisample = 5, kTarget2DMultisampleArray = 6, kTargetRectangle = 7, kTargetCube = 8,
              kTargetCubeArray = 9, kTargetBuffer = 10;

// NVNtextureView: vive dentro del struct del juego, que reserva 16 bytes en la pila (main+0x5c786c: detrás va el NVNcopyRegion;
// con 28 se pisaba). flags dice qué campos valen.
struct TextureViewDesc {
    uint8_t flags, depth_stencil_mode;
    int8_t base_level, levels;
    int16_t base_layer, layers;
    uint16_t format;
    uint8_t target, pad;
    uint8_t swizzle[4];
};
static_assert(sizeof(TextureViewDesc) == 16);
constexpr uint16_t kViewLevels = 1, kViewLayers = 2, kViewFormat = 4, kViewTarget = 8, kViewDepthStencil = 16,
                   kViewSwizzle = 32;

struct Texture {
    // Único en toda la ejecución (nunca se reutiliza, al contrario que la dirección del objeto): clave de
    // las cachés de vistas. Cambia al reinicializar o finalizar la textura.
    uint64_t serial = 0;
    uint64_t init_serial = 0;  // el serial de su nvnTextureInitialize (el de arriba cambia también al soltar la imagen)
    TextureDesc desc{};
    TextureLayout layout;
    uint8_t* storage = nullptr;  // memoria del juego donde están sus texels (si los sube la CPU)
    size_t storage_size = 0;     // lo que queda de su pool desde ahí
    // Vulkan, creado cuando hace falta:
    VkImage image = VK_NULL_HANDLE;
    GpuAllocation memory;  // dentro de un bloque compartido o propia (gpu_memory.h)
    uint64_t gpu_bytes = 0;
    VkFormat vk_format = VK_FORMAT_UNDEFINED;
    VkImageAspectFlags aspect = 0;
    uint32_t layers = 1;
    bool vk_failed = false;    // no se pudo crear en Vulkan (formato sin soporte…): no reintentar
    bool mutable_format = true;  // imagen con MUTABLE_FORMAT: admite vistas con otro formato (ejecutor)
    uint64_t retry_frame = 0;  // sin memoria al crearla: no se reintenta antes de este frame
    uint8_t oom_retries = 0;   // fallos seguidos por falta de memoria (espacia los reintentos; 0 al conseguirla)
    uint64_t oom_freed_mark = 0;  // gpu_freed_bytes() en su último fallo por falta de memoria
    bool reclaimed = false;    // su imagen se liberó porque otra textura ocupó su memoria (perfil: ¿se vuelve a usar?)
    bool reclaim_protected = false;  // ya contada como protegida (perfil: imágenes, no eventos)
    bool gpu_written = false;  // ha sido render target o destino de una copia: no se sube de la CPU
    bool uploaded = false;
    uint64_t upload_submit = 0;  // envío que la subió por última vez (reupload_after_recovery)
    // nvnTextureWriteTexels: cuántas escrituras lleva y cuántas había al subirla (si difieren, se resube). Con texels_mutex().
    uint64_t texel_writes = 0, texel_uploaded = 0;
    struct DirtyRect {  // en bloques, fin exclusivo; vacío si x1 == 0
        uint16_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    };
    std::vector<DirtyRect> texel_dirty;  // [capa * niveles + nivel]: escrito y sin subir
    uint32_t texel_next = 0;           // por dónde sigue la subida por partes (todas acaban llegando)
    uint64_t content_hash = 0;   // de su memoria al subirla: si cambia, el juego la ha reescrito
    std::vector<uint8_t> sample_ref;  // texturas con rectángulos: bytes muestreados (los de content_hash) tal como se subieron
    uint64_t checked_frame = ~uint64_t{0};
  // DEPURACIÓN (diag_resubir_todo): la última ronda de resubida que la vio
    float clear_color[4] = {};  // último ClearColor (para presentar antes de tener render real)
    bool cleared = false;
    // Ejecutor: la última vista muestreada (válida si view_memo_serial == serial).
    VkImageView view_memo = VK_NULL_HANDLE;
    uint64_t view_memo_serial = 0;
    TextureViewDesc view_memo_desc{};
};

// Protege los texels que escribe nvnTextureWriteTexels mientras el ejecutor los copia. Orden: executor_mutex() y después este.
std::mutex& texels_mutex();

// Libera la imagen de Vulkan de una textura (texture.cpp); el objeto sigue siendo válido.
void release_texture_gpu(Texture& t);
uint64_t next_texture_serial();
// Memoria de GPU de las texturas vivas (DEPURACIÓN/perfil).
extern std::atomic<uint64_t> g_texture_gpu_bytes, g_texture_gpu_images;

struct SamplerDesc {  // NVNsamplerBuilder (≤ 96 bytes)
    void* device;
    uint8_t min_filter, mag_filter, wrap[3], compare_mode, compare_func, reduction;
    float max_anisotropy, lod_min, lod_max, lod_bias;
    float border[4];
};
static_assert(sizeof(SamplerDesc) <= 96);

struct Sampler {
    SamplerDesc desc{};
    VkSampler vk = VK_NULL_HANDLE;
    VkSampler vk_flat = VK_NULL_HANDLE;  // sin el anisotrópico forzado: texturas de un nivel
};

struct TexturePoolEntry {
    Texture* texture = nullptr;
    TextureViewDesc view{};
};

struct DescriptorPool {
    void* memory_pool = nullptr;
    int64_t offset = 0;
    int count = 0;
    std::vector<TexturePoolEntry> textures;  // pool de texturas: id -> textura + vista
    std::vector<Sampler*> samplers;          // pool de samplers: id -> sampler
};

struct ProgramStage {
    // Geometry shader de la compactación de NieR (pre-pase de profundidad): escribe la lista de triángulos visibles y sus
    // argumentos indirectos, que ya no usamos (el pase de color dibuja la malla entera, ver culled_draws_).
    bool compaction_gs = false;
    uint64_t code = 0;  // dirección del código (NVN solo lo lee al dibujar: se traduce en el executor)
    // Sección de control: NVN solo la lee en nvnProgramSetShaders, y el juego puede liberar o reutilizar ese búfer
    // después (al cargar una partida, con el siguiente fichero). Se copia allí; `control` apunta a la copia.
    // Se leen hasta +0x758 (compute: +0x708 inicio del código, +0x748 workgroup, +0x754 memoria compartida; todos:
    // +0x700/+0x704 las constantes). Si el búfer del juego se acaba antes, la copia es más corta y la etapa no se traduce.
    static constexpr size_t kControlBytes = 0x758;
    std::vector<uint8_t> control_copy;
    const void* control = nullptr;
    // Constantes del propio shader (su c1): el compilador las deja tras el código, en
    // code + control[0x700] hasta code + control[0x704].
    uint64_t constants = 0;
    uint32_t constants_size = 0;
    bool tried = false;
    nvnshader::Translated shader;
    VkShaderModule module = VK_NULL_HANDLE;
    // Geometry: módulos por (genéricos que escribe el vertex shader, topología de entrada).
    std::unordered_map<uint64_t, VkShaderModule> variants;
};

struct Program {
    std::vector<ProgramStage> stages;
    uint64_t generation = 0;
};

struct Window {
    void* native_window = nullptr;
    std::atomic<int> present_interval{1};  // el juego lo cambia desde su hilo; el presentador lo lee desde el suyo
    std::vector<void*> textures;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkExtent2D extent{};
    VkFormat format = VK_FORMAT_UNDEFINED;  // el del swapchain (el HUD lo necesita)
    std::vector<VkImage> images;
    std::vector<VkSemaphore> rendered;  // uno por imagen: solo al readquirirla se sabe que la presentación consumió su espera
    // El swapchain ya no vale (OUT_OF_DATE / SURFACE_LOST, una imagen adquirida que no se pudo presentar) o no se pudo
    // crear: el presentador lo rehace antes de seguir (window.cpp, como mucho un intento por segundo).
    bool recreate = false;
    int next_texture = 0;
    uint64_t presented = 0;
};

extern Objects<MemoryPool> g_memory_pools;
extern Objects<Texture> g_textures;
extern Objects<Window> g_windows;
extern Objects<DescriptorPool> g_texture_pools, g_sampler_pools;

Program* find_program(const void* program);
// La memoria del juego [address, address+size) se ha creado o liberado como memory pool: lo que el ejecutor guarde de
// ese rango (copias en la GPU, caché de vértices) deja de valer. Lo aplica el ejecutor al empezar el siguiente envío.
// Desde cualquier hilo.
// TextureStorage: una textura (serial) se ha inicializado sobre [address, address+size). NieR casi nunca finaliza sus
// texturas: deja los objetos y reutiliza su memoria para texturas nuevas. En la Switch eso no cuesta nada (los texels
// están en esa memoria); aquí cada una tenía su imagen de Vulkan para siempre: ~12.000 imágenes y ~3 GB a las 4 h.
enum class MemoryEvent { PoolInitialize, PoolFinalize, TextureStorage };
void note_memory_event(MemoryEvent kind, uint64_t address, uint64_t size, uint64_t serial = 0);
// Traduce la etapa la primera vez que se usa (program.cpp); false si no se pudo.
bool ensure_translated(ProgramStage& stage);
// Geometry: el módulo para un vertex shader que escribe `previous_stores` y una topología de entrada de
// Eden; VK_NULL_HANDLE si no se puede traducir.
VkShaderModule geometry_variant(ProgramStage& stage, uint64_t previous_stores, int input_topology);
// DEPURACIÓN: guarda el código de la etapa en <datos>/shaders/<name>.code.
void dump_stage_code(const ProgramStage& stage, const std::string& name);

// Handles de NVN (nuestro formato): separados = id; combinado = sampler << 32 | textura.
inline uint32_t handle_texture_id(uint64_t h) { return static_cast<uint32_t>(h & 0xFFFFFFFF); }
inline uint32_t handle_sampler_id(uint64_t h) { return static_cast<uint32_t>(h >> 32); }

// Presenta en pantalla la textura index de la ventana (window.cpp).
void present(Window& window, int index);
// Tras adquirir o presentar en el swapchain de `window`: OUT_OF_DATE / SURFACE_LOST piden rehacerlo (window.cpp).
void note_swapchain_result(Window& window, VkResult r);
// Saca la ventana de la tabla (ya no se admiten presents suyos) y espera a que la cola termine los admitidos
// (executor.cpp). Lo que devuelve ya no lo usa nadie más.
std::unique_ptr<Window> retire_window(const void* window);

}  // namespace nvn
