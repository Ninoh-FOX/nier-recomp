// Ver logros_datos.h. Formatos (todos deducidos de los ficheros del juego):
//  - CPK: cabecera "CPK " con una tabla @UTF (big-endian) en +0x10; su fila trae TocOffset/TocSize/ContentOffset. El TOC
//    ("TOC " + @UTF) da por fichero DirName, FileName, FileSize, ExtractSize y FileOffset (desde el menor de TocOffset y
//    ContentOffset). Si FileSize < ExtractSize, el fichero va en CRILAYLA.
//  - DAT de Platinum: "DAT\0", n, y los offsets de las tablas de offsets, extensiones, nombres (con su longitud fija
//    delante) y tamaños.
//  - MCD: 5 pares (offset, cuenta) de mensajes, símbolos, glifos, fuentes y eventos. Evento = id, mensaje, nombre[32];
//    mensaje -> párrafos -> líneas; una línea son pares u16 (símbolo, interletraje), 0x8001 espacio (+ancho),
//    0x8000 fin; el símbolo da el carácter UTF-16.
//  - WTA/WTP: la WTA trae offset y tamaño de cada textura en la WTP y su cabecera ".tex" (formato NVN en +4, ancho en
//    +0xc, alto en +0x10).
#include "nnsdk/logros_datos.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <memory>

#include "astcenc.h"
#include "nnsdk/nvn/layout.h"

namespace logros {
namespace {

using Bytes = std::vector<uint8_t>;

uint32_t be32(const uint8_t* p) { return uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3]; }
uint16_t be16(const uint8_t* p) { return static_cast<uint16_t>(p[0] << 8 | p[1]); }
uint32_t le32(const Bytes& b, size_t o) {
    uint32_t v = 0;
    if (o + 4 <= b.size()) memcpy(&v, b.data() + o, 4);
    return v;
}
uint16_t le16(const Bytes& b, size_t o) {
    uint16_t v = 0;
    if (o + 2 <= b.size()) memcpy(&v, b.data() + o, 2);
    return v;
}

struct File {
    FILE* f = nullptr;
    explicit File(const std::string& path) : f(fopen(path.c_str(), "rb")) {}
    ~File() {
        if (f) fclose(f);
    }
    bool read(uint64_t off, size_t n, Bytes* out) {
        out->resize(n);
        return f && fseeko(f, static_cast<off_t>(off), SEEK_SET) == 0 && fread(out->data(), 1, n, f) == n;
    }
};

// Una tabla @UTF: filas de columnas con nombre; solo los tipos que usan las tablas de un CPK.
struct UtfValue {
    uint64_t n = 0;
    std::string s;
};
using UtfRow = std::map<std::string, UtfValue>;

bool parse_utf(const uint8_t* b, size_t avail, std::vector<UtfRow>* rows) {
    if (avail < 32 || memcmp(b, "@UTF", 4) != 0) return false;
    const uint32_t size = be32(b + 4);
    if (size + 8 > avail) return false;
    const uint8_t* t = b + 8;
    const uint32_t rows_off = be32(t), str_off = be32(t + 4), data_off = be32(t + 8);
    const uint16_t ncols = be16(t + 16), row_len = be16(t + 18);
    const uint32_t nrows = be32(t + 20);
    if (str_off > size || data_off > size || rows_off > size) return false;
    auto cstr = [&](uint32_t o) -> std::string {
        std::string s;
        for (size_t k = str_off + o; k < data_off && t[k]; k++) s += static_cast<char>(t[k]);
        return s;
    };
    // Valor de tipo `type` en t+p (avanza p). false si se sale.
    auto value = [&](uint32_t& p, uint8_t type, UtfValue* v) {
        static const uint8_t widths[] = {1, 1, 2, 2, 4, 4, 8, 8, 4};
        if (type <= 8) {
            const uint8_t w = widths[type];
            if (p + w > size) return false;
            uint64_t n = 0;
            for (int k = 0; k < w; k++) n = n << 8 | t[p + k];
            v->n = n, p += w;
            return true;
        }
        if (type == 0xa) {
            if (p + 4 > size) return false;
            v->s = cstr(be32(t + p)), p += 4;
            return true;
        }
        if (type == 0xb) {  // datos: offset y tamaño (no los usa nadie aquí)
            if (p + 8 > size) return false;
            p += 8;
            return true;
        }
        return false;
    };
    struct Col {
        std::string name;
        uint8_t type, storage;
        UtfValue constant;
    };
    std::vector<Col> cols;
    uint32_t p = 24;
    for (uint16_t c = 0; c < ncols; c++) {
        if (p + 5 > size) return false;
        Col col{cstr(be32(t + p + 1)), static_cast<uint8_t>(t[p] & 0x0f), static_cast<uint8_t>(t[p] & 0xf0), {}};
        p += 5;
        if (col.storage == 0x30 && !value(p, col.type, &col.constant)) return false;
        cols.push_back(col);
    }
    for (uint32_t r = 0; r < nrows; r++) {
        uint32_t q = rows_off + r * row_len;
        UtfRow row;
        for (const Col& col : cols) {
            UtfValue v;
            if (col.storage == 0x50) {
                if (!value(q, col.type, &v)) return false;
            } else if (col.storage == 0x30) {
                v = col.constant;
            }
            row[col.name] = v;
        }
        rows->push_back(std::move(row));
    }
    return true;
}

// CRILAYLA: datos comprimidos leídos hacia atrás bit a bit desde el final, más 0x100 bytes sin comprimir al principio.
bool crilayla(const Bytes& in, Bytes* out) {
    if (in.size() < 16 || memcmp(in.data(), "CRILAYLA", 8) != 0) return false;
    const uint32_t usize = le32(in, 8), hsize = le32(in, 12);
    if (size_t{16} + hsize + 0x100 > in.size()) return false;
    const uint8_t* src = in.data() + 16;
    Bytes body(usize);
    int64_t pos = static_cast<int64_t>(hsize) - 1;
    uint32_t pool = 0, left = 0;
    bool bad = false;
    auto bits = [&](int n) {
        uint32_t v = 0;
        while (n) {
            if (!left) {
                if (pos < 0) {
                    bad = true;
                    return 0u;
                }
                pool = src[pos--], left = 8;
            }
            const int take = std::min<int>(static_cast<int>(left), n);
            v = v << take | ((pool >> (left - take)) & ((1u << take) - 1));
            left -= take, n -= take;
        }
        return v;
    };
    int64_t o = static_cast<int64_t>(usize) - 1;
    while (o >= 0 && !bad) {
        if (bits(1)) {
            const uint32_t back = bits(13) + 3;
            uint32_t len = 3;
            static const int level[] = {2, 3, 5, 8};
            for (int i = 0;; i++) {
                const int lv = level[std::min(i, 3)];
                const uint32_t n = bits(lv);
                len += n;
                if (n != (1u << lv) - 1) break;
                if (bad) return false;
            }
            for (uint32_t k = 0; k < len && o >= 0; k++, o--) {
                if (static_cast<uint64_t>(o) + back >= usize) return false;
                body[o] = body[o + back];
            }
        } else {
            body[o--] = static_cast<uint8_t>(bits(8));
        }
    }
    if (bad) return false;
    out->assign(in.begin() + 16 + hsize, in.begin() + 16 + hsize + 0x100);
    out->insert(out->end(), body.begin(), body.end());
    return true;
}

// Un fichero de un CPK por su nombre (sin directorio), ya descomprimido.
bool cpk_file(const std::string& path, const std::string& name, Bytes* out, std::string* error) {
    File f(path);
    Bytes head;
    if (!f.read(0, 0x800, &head) || memcmp(head.data(), "CPK ", 4) != 0) return *error = "no se puede leer " + path, false;
    std::vector<UtfRow> hdr;
    if (!parse_utf(head.data() + 0x10, head.size() - 0x10, &hdr) || hdr.empty()) return *error = "cabecera CPK", false;
    const uint64_t toc_off = hdr[0]["TocOffset"].n, toc_size = hdr[0]["TocSize"].n, content = hdr[0]["ContentOffset"].n;
    Bytes toc;
    if (!toc_size || toc_size > (64u << 20) || !f.read(toc_off, toc_size, &toc) || memcmp(toc.data(), "TOC ", 4) != 0)
        return *error = "TOC del CPK", false;
    std::vector<UtfRow> rows;
    if (!parse_utf(toc.data() + 0x10, toc.size() - 0x10, &rows)) return *error = "tabla del TOC", false;
    const uint64_t base = content && content < toc_off ? content : toc_off;
    for (UtfRow& r : rows) {
        if (r["FileName"].s != name) continue;
        const uint64_t size = r["FileSize"].n, extract = r["ExtractSize"].n;
        if (!size || size > (64u << 20) || extract > (64u << 20)) return *error = name + ": tamaño", false;
        Bytes raw;
        if (!f.read(base + r["FileOffset"].n, size, &raw)) return *error = name + ": lectura", false;
        if (raw.size() >= 8 && memcmp(raw.data(), "CRILAYLA", 8) == 0) {
            if (!crilayla(raw, out) || out->size() != extract) return *error = name + ": CRILAYLA", false;
        } else {
            *out = std::move(raw);
        }
        return true;
    }
    return *error = name + " no está en el CPK", false;
}

// Un fichero de un DAT de Platinum.
bool dat_file(const Bytes& d, const std::string& name, Bytes* out) {
    if (d.size() < 0x18 || memcmp(d.data(), "DAT\0", 4) != 0) return false;
    const uint32_t n = le32(d, 4), offsets = le32(d, 8), names = le32(d, 16), sizes = le32(d, 20);
    const uint32_t len = le32(d, names);
    if (!len || len > 256) return false;
    for (uint32_t k = 0; k < n; k++) {
        const size_t at = size_t{names} + 4 + size_t{k} * len;
        if (at + len > d.size()) return false;
        const std::string entry(reinterpret_cast<const char*>(d.data() + at), strnlen(reinterpret_cast<const char*>(d.data() + at), len));
        if (entry != name) continue;
        const uint32_t o = le32(d, offsets + 4 * k), s = le32(d, sizes + 4 * k);
        if (size_t{o} + s > d.size()) return false;
        out->assign(d.begin() + o, d.begin() + o + s);
        return true;
    }
    return false;
}

void append_utf8(std::string* s, uint32_t c) {
    if (c < 0x80) {
        *s += static_cast<char>(c);
    } else if (c < 0x800) {
        *s += static_cast<char>(0xc0 | c >> 6), *s += static_cast<char>(0x80 | (c & 0x3f));
    } else {
        *s += static_cast<char>(0xe0 | c >> 12), *s += static_cast<char>(0x80 | ((c >> 6) & 0x3f)),
            *s += static_cast<char>(0x80 | (c & 0x3f));
    }
}

// Texto de los eventos "<key>NN" de un MCD (key, p. ej., "CORE_ACHIEVEMENT_HELP_"): NN -> líneas.
std::map<int, std::vector<std::u16string>> mcd_help(const Bytes& d, const char* key = "CORE_ACHIEVEMENT_HELP_") {
    std::map<int, std::vector<std::u16string>> out;
    const uint32_t mo = le32(d, 0), so = le32(d, 8), sc = le32(d, 12), eo = le32(d, 32), ec = le32(d, 36);
    const size_t key_len = strlen(key);
    for (uint32_t e = 0; e < ec && e < 100000; e++) {
        const size_t at = size_t{eo} + 40 * e;
        if (at + 40 > d.size()) break;
        const char* name = reinterpret_cast<const char*>(d.data() + at + 8);
        if (strncmp(name, key, key_len) != 0) continue;
        const int nn = atoi(name + key_len);
        const uint32_t msg = le32(d, at + 4);
        const uint32_t po = le32(d, mo + 16 * msg), pc = le32(d, mo + 16 * msg + 4);
        std::vector<std::u16string> lines;
        for (uint32_t p = 0; p < pc && p < 16; p++) {
            const uint32_t lo = le32(d, po + 20 * p), lc = le32(d, po + 20 * p + 4);
            for (uint32_t l = 0; l < lc && l < 16; l++) {
                const uint32_t co = le32(d, lo + 24 * l), units = le32(d, lo + 24 * l + 8);
                std::u16string line;
                for (uint32_t k = 0; k < units && k < 4096;) {
                    const uint16_t c = le16(d, co + 2 * k);
                    if (c == 0x8000) break;
                    if (c == 0x8001) {
                        line += u' ';
                    } else if (c < 0x8000 && c < sc) {
                        line += static_cast<char16_t>(le16(d, so + 8 * c + 2));
                    }
                    k += 2;
                }
                lines.push_back(line);
            }
        }
        out[nn] = lines;
    }
    return out;
}

}  // namespace

const char* language_suffix(int language) {
    static const char* const kSuffix[kLanguages] = {"", "_us", "_fr", "_it", "_de", "_es", "_ru", "_nl", "_cn", "_tw", "_kr"};
    return language >= 0 && language < kLanguages ? kSuffix[language] : nullptr;
}

namespace {

// Los títulos de un MCD (CORE_ACHIEVEMENT_HELP_NN = "<etiqueta>\n<título en una o más líneas>") en titles[id], solo
// en los que aún estén vacíos. Las líneas del título se unen (con espacio entre letras latinas; sin él en japonés,
// chino y coreano); se quitan las comillas que lo rodean (「」 o “”); 0x80, que el juego dibuja como «…», pasa a U+2026.
int fill_titles(const Bytes& mcd, std::vector<std::string>* titles) {
    const auto help = mcd_help(mcd);
    int found = 0;
    for (int id = 0; id < kCount; id++) {
        if (!(*titles)[id].empty()) continue;
        auto it = help.find(id + 1);
        if (it == help.end() || it->second.empty()) continue;
        const std::vector<std::u16string>& lines = it->second;
        std::u16string t;
        for (size_t l = lines.size() > 1 ? 1 : 0; l < lines.size(); l++) {
            std::u16string line = lines[l];
            while (!line.empty() && line.back() == u' ') line.pop_back();
            while (!line.empty() && line.front() == u' ') line.erase(0, 1);
            if (line.empty()) continue;
            if (!t.empty() && t.back() < 0x2e80 && line.front() < 0x2e80) t += u' ';
            t += line;
        }
        for (char16_t& c : t)
            if (c == 0x80) c = 0x2026;
        if (t.size() >= 2 && ((t.front() == u'「' && t.back() == u'」') || (t.front() == u'“' && t.back() == u'”')))
            t = t.substr(1, t.size() - 2);
        // Solo el plano básico: el texto va a NewStringUTF (UTF-8 modificado), donde un carácter de 4 bytes no vale.
        // Ningún título del juego sale de él; un par sustituto (o uno suelto) se cambia por U+FFFD.
        std::string s;
        for (size_t k = 0; k < t.size(); k++) {
            const uint32_t c = t[k];
            if (c >= 0xd800 && c < 0xe000) {
                if (c < 0xdc00 && k + 1 < t.size() && t[k + 1] >= 0xdc00 && t[k + 1] < 0xe000) k++;
                append_utf8(&s, 0xfffd);
            } else {
                append_utf8(&s, c);
            }
        }
        (*titles)[id] = s;
        found += !s.empty();
    }
    return found;
}

}  // namespace

// Los títulos están en ui_core_2<sufijo>.dat -> messcore_2.mcd en los 11 idiomas; ui_core<sufijo>.dat -> messcore.mcd
// los trae en casi todos menos en chino (allí solo «实绩NN»): se usa solo para lo que falte en el primero.
bool load_titles(const std::string& romfs, int language, std::vector<std::string>* titles, std::string* error) {
    const char* suffix = language_suffix(language);
    if (!suffix) return *error = "idioma " + std::to_string(language), false;
    titles->assign(kCount, std::string());
    int found = 0;
    std::string errors;
    const struct {
        const char* dat;
        const char* mcd;
    } kSources[] = {{"ui_core_2", "messcore_2.mcd"}, {"ui_core", "messcore.mcd"}};
    for (const auto& src : kSources) {
        if (found == kCount) break;
        Bytes dat, mcd;
        std::string e;
        if (!cpk_file(romfs + "/data009.cpk", std::string(src.dat) + suffix + ".dat", &dat, &e)) {
            errors += (errors.empty() ? "" : "; ") + e;
            continue;
        }
        if (!dat_file(dat, src.mcd, &mcd)) {
            errors += (errors.empty() ? "" : "; ") + std::string(src.mcd);
            continue;
        }
        found += fill_titles(mcd, titles);
    }
    if (!found) return *error = "sin títulos de logros" + (errors.empty() ? "" : " (" + errors + ")"), false;
    return true;
}

// Las palabras de la leyenda de botones de los menús del juego: CORE_BTN_HELP_01..03 de ui_core<sufijo>.dat ->
// messcore.mcd («Seleccionar», «Confirmar», «Atrás»), presentes en los 11 idiomas.
bool load_button_help(const std::string& romfs, int language, std::string words[3], std::string* error) {
    const char* suffix = language_suffix(language);
    if (!suffix) return *error = "idioma " + std::to_string(language), false;
    Bytes dat, mcd;
    if (!cpk_file(romfs + "/data009.cpk", std::string("ui_core") + suffix + ".dat", &dat, error)) return false;
    if (!dat_file(dat, "messcore.mcd", &mcd)) return *error = "messcore.mcd", false;
    const auto help = mcd_help(mcd, "CORE_BTN_HELP_");
    for (int k = 0; k < 3; k++) {
        words[k].clear();
        const auto it = help.find(k + 1);
        if (it == help.end() || it->second.empty()) return *error = "CORE_BTN_HELP_0" + std::to_string(k + 1), false;
        for (char16_t c : it->second[0]) {
            // Como en los títulos: sin sustitutos (NewStringUTF no admite UTF-8 de 4 bytes).
            append_utf8(&words[k], (c >= 0xd800 && c <= 0xdfff) ? 0xfffd : (c == 0x80 ? 0x2026 : c));
        }
    }
    return true;
}

bool load_icon(const std::string& romfs, int number, std::vector<uint8_t>* rgba, std::string* error) {
    char base[40];
    snprintf(base, sizeof base, "misctex_trophy_%02d", number);
    Bytes dtt, dat, wta, wtp;
    if (!cpk_file(romfs + "/data009.cpk", std::string(base) + ".dtt", &dtt, error)) return false;
    if (!cpk_file(romfs + "/data009.cpk", std::string(base) + ".dat", &dat, error)) return false;
    if (!dat_file(dat, std::string(base) + ".wta", &wta) || !dat_file(dtt, std::string(base) + ".wtp", &wtp))
        return *error = std::string(base) + ": wta/wtp", false;
    if (wta.size() < 0x20 || memcmp(wta.data(), "WTB\0", 4) != 0 || le32(wta, 8) < 1) return *error = "WTA", false;
    const uint32_t offset = le32(wta, le32(wta, 12)), size = le32(wta, le32(wta, 16)), info = le32(wta, 28);
    if (info + 0x14 > wta.size() || memcmp(wta.data() + info, ".tex", 4) != 0) return *error = "WTA sin .tex", false;
    const uint32_t format = le32(wta, info + 4), width = le32(wta, info + 12), height = le32(wta, info + 16);
    if (format != 0x7d || width != kIconSize || height != kIconSize) {
        char m[96];
        snprintf(m, sizeof m, "%s: formato 0x%x %ux%u (se esperaba ASTC 6x6 256x256)", base, format, width, height);
        return *error = m, false;
    }
    const nvn::TextureLayout layout = nvn::compute_layout(width, height, 1, 1, 1, 16, 6, 6, false, 0, false);
    const nvn::LevelLayout& lv = layout.levels[0];
    if (size_t{offset} + lv.size > wtp.size() || size < lv.size) return *error = std::string(base) + ": WTP corta", false;
    Bytes blocks(size_t{lv.width_blocks} * lv.height_blocks * 16);
    nvn::deswizzle_level(lv, 16, wtp.data() + offset, blocks.data());

    astcenc_config config;
    if (astcenc_config_init(ASTCENC_PRF_LDR, 6, 6, 1, ASTCENC_PRE_FASTEST, ASTCENC_FLG_DECOMPRESS_ONLY, &config) != ASTCENC_SUCCESS)
        return *error = "astcenc_config_init", false;
    astcenc_context* ctx = nullptr;
    if (astcenc_context_alloc(&config, 1, &ctx, nullptr) != ASTCENC_SUCCESS) return *error = "astcenc_context_alloc", false;
    rgba->assign(size_t{width} * height * 4, 0);
    void* slices[1] = {rgba->data()};
    astcenc_image image{width, height, 1, ASTCENC_TYPE_U8, slices};
    const astcenc_swizzle swizzle{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
    const astcenc_error r = astcenc_decompress_image(ctx, blocks.data(), blocks.size(), &image, &swizzle, 0);
    astcenc_context_free(ctx);
    if (r != ASTCENC_SUCCESS) return *error = std::string("astcenc: ") + astcenc_get_error_string(r), false;
    return true;
}

}  // namespace logros
