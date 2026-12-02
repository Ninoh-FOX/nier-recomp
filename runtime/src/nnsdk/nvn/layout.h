#pragma once
// Disposición de texturas en memoria de la GPU Tegra X1 (la que asume el juego al escribir sus
// texturas ya "swizzleadas", tal como vienen en sus archivos): block-linear con GOBs de 64 bytes x 8
// filas y bloques de 1..32 GOBs de alto, o lineal con stride (flag LINEAR).

#include <cstddef>
#include <cstdint>
#include <vector>

namespace nvn {

struct LevelLayout {
    size_t offset;               // desde el inicio de la capa
    size_t size;
    uint32_t width, height, depth;          // en texels
    uint32_t width_blocks, height_blocks;   // en bloques del formato (4x4 en BCn, 6x6 en ASTC 6x6…)
    uint32_t block_height_gobs;             // alto del bloque block-linear, en GOBs
    uint32_t block_depth;
};

struct TextureLayout {
    bool linear = false;
    uint32_t stride = 0;  // solo lineal
    uint32_t bytes_per_block = 4, block_w = 1, block_h = 1;
    std::vector<LevelLayout> levels;
    size_t layer_size = 0;  // tamaño de una capa (todas sus mips), alineado al bloque
    uint32_t layers = 1;
    size_t total_size() const { return layer_size * layers; }
};

TextureLayout compute_layout(uint32_t width, uint32_t height, uint32_t depth, uint32_t layers, uint32_t levels,
                             uint32_t bytes_per_block, uint32_t block_w, uint32_t block_h, bool linear, uint32_t stride,
                             bool is_3d);

// Copia un nivel de una capa de block-linear (src) a lineal compacto (dst, filas de width_blocks).
void deswizzle_level(const LevelLayout& level, uint32_t bytes_per_block, const uint8_t* src, uint8_t* dst);


// Una región 2D de un nivel (primera capa en z), en bloques y bytes: dst compacto, filas de row_bytes.
void deswizzle_rect(const LevelLayout& level, uint32_t bytes_per_block, const uint8_t* src, uint32_t y0, uint32_t rows, uint32_t x0,
                    uint32_t row_bytes, uint8_t* dst);

// Inverso de la disposición para un byte de un nivel 2D block-linear (block_depth 1), con off desde el inicio del nivel: x en bytes
// e y en filas de bloques. Los 16 bytes alineados que empiezan en off son contiguos en x. false si cae en el relleno del nivel.
bool locate_byte(const LevelLayout& level, uint32_t bytes_per_block, size_t off, uint32_t* x, uint32_t* y);

// Lo inverso para una región: copia `rows` filas de `row_bytes` bytes (pitch entre filas; src apunta a la primera) al plano z de
// un nivel block-linear, desde la fila de bloques y0 y el byte x0. No comprueba límites: los recorta quien llama.
void swizzle_rows(const LevelLayout& level, uint32_t bytes_per_block, uint8_t* dst, uint32_t z, uint32_t y0, uint32_t rows,
                  uint32_t x0, uint32_t row_bytes, const uint8_t* src, ptrdiff_t pitch);

}  // namespace nvn
