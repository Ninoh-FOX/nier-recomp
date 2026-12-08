// nn::util: conversión entre UTF-8 y UTF-16 (orden de bytes nativo). Antes eran stubs que
// devolvían Success sin escribir nada: el envoltorio del juego (main+0x9a57a8) convierte con
// ConvertStringUtf8ToUtf16Native, pide la longitud con GetLengthOfConvertedStringUtf8ToUtf16Native
// y pone el terminador en esa posición, así que con longitud 0 las cifras formateadas en UTF-8
// (G y EXP de tiendas, precios y recompensas de misión) salían vacías.
//
// La dirección inversa (main+0x9a5c30, main+0x9a5da0) convierte con terminador y no mira el resultado.

#include <climits>
#include <cstddef>
#include <cstdint>

namespace nn::util {

enum CharacterEncodingResult : int {
    CharacterEncodingResult_Success = 0,
    CharacterEncodingResult_InsufficientLength = 1,
    CharacterEncodingResult_InvalidFormat = 2,
};

namespace {

// Decodifica un punto de código de src[i..end) y avanza i. Rechaza secuencias sobrelargas,
// suplentes (U+D800..U+DFFF) y valores por encima de U+10FFFF, como el SDK.
bool decode_utf8(const unsigned char* src, size_t end, size_t& i, uint32_t& cp) {
    unsigned char c = src[i];
    size_t extra;
    uint32_t min;
    if (c < 0x80) {
        cp = c;
        i++;
        return true;
    } else if ((c & 0xE0) == 0xC0) {
        cp = c & 0x1F, extra = 1, min = 0x80;
    } else if ((c & 0xF0) == 0xE0) {
        cp = c & 0x0F, extra = 2, min = 0x800;
    } else if ((c & 0xF8) == 0xF0) {
        cp = c & 0x07, extra = 3, min = 0x10000;
    } else {
        return false;
    }
    if (end - i <= extra) return false;
    for (size_t k = 1; k <= extra; k++) {
        unsigned char cc = src[i + k];
        if ((cc & 0xC0) != 0x80) return false;
        cp = cp << 6 | (cc & 0x3F);
    }
    if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
    i += extra + 1;
    return true;
}

// Decodifica un punto de código de src[i..] (UTF-16 terminado en 0) y avanza i.
bool decode_utf16(const uint16_t* src, size_t& i, uint32_t& cp) {
    uint32_t u = src[i];
    if (u < 0xD800 || u > 0xDFFF) {
        cp = u;
        i++;
        return true;
    }
    if (u > 0xDBFF) return false;  // suplente bajo suelto
    uint32_t lo = src[i + 1];
    if (lo < 0xDC00 || lo > 0xDFFF) return false;  // incluye el terminador
    cp = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
    i += 2;
    return true;
}

int utf8_units(uint32_t cp) { return cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4; }

size_t c_strlen(const char* s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

}  // namespace

// Unidades UTF-16 de src, sin terminador: hasta srcLength bytes o el primer NUL, lo que llegue antes,
// igual que la conversión. Si contara más allá del NUL, el envoltorio del juego pondría el terminador
// después de lo que Convert escribió (y quizá fuera del búfer).
CharacterEncodingResult GetLengthOfConvertedStringUtf8ToUtf16Native(int* pOutLength, const char* pSrc,
                                                                    int srcLength) {
    if (srcLength < 0) return CharacterEncodingResult_InvalidFormat;
    auto* src = reinterpret_cast<const unsigned char*>(pSrc);
    size_t end = 0;
    while (end < static_cast<size_t>(srcLength) && src[end]) end++;
    int len = 0;  // no desborda: cada unidad UTF-16 sale de al menos un byte y end <= INT_MAX
    for (size_t i = 0; i < end;) {
        uint32_t cp;
        if (!decode_utf8(src, end, i, cp)) return CharacterEncodingResult_InvalidFormat;
        len += cp >= 0x10000 ? 2 : 1;
    }
    *pOutLength = len;
    return CharacterEncodingResult_Success;
}

// pSrc termina en 0; la salida también, y dstLength (en unidades de 16 bits) cuenta el terminador.
// En error deja en pOutDst el prefijo convertido, terminado.
CharacterEncodingResult ConvertStringUtf8ToUtf16Native(uint16_t* pOutDst, int dstLength, const char* pSrc) {
    if (dstLength <= 0) return CharacterEncodingResult_InsufficientLength;
    auto* src = reinterpret_cast<const unsigned char*>(pSrc);
    size_t end = c_strlen(pSrc);
    int o = 0;  // siempre < dstLength
    for (size_t i = 0; i < end;) {
        uint32_t cp;
        if (!decode_utf8(src, end, i, cp)) {
            pOutDst[o] = 0;
            return CharacterEncodingResult_InvalidFormat;
        }
        int need = cp >= 0x10000 ? 2 : 1;
        if (need >= dstLength - o) {
            pOutDst[o] = 0;
            return CharacterEncodingResult_InsufficientLength;
        }
        if (need == 2) {
            cp -= 0x10000;
            pOutDst[o++] = static_cast<uint16_t>(0xD800 + (cp >> 10));
            pOutDst[o++] = static_cast<uint16_t>(0xDC00 + (cp & 0x3FF));
        } else {
            pOutDst[o++] = static_cast<uint16_t>(cp);
        }
    }
    pOutDst[o] = 0;
    return CharacterEncodingResult_Success;
}

// Bytes UTF-8 de pSrc (terminado en 0), sin terminador.
CharacterEncodingResult GetLengthOfConvertedStringUtf16NativeToUtf8(int* pOutLength, const uint16_t* pSrc) {
    int len = 0;
    for (size_t i = 0; pSrc[i];) {
        uint32_t cp;
        if (!decode_utf16(pSrc, i, cp)) return CharacterEncodingResult_InvalidFormat;
        int need = utf8_units(cp);
        if (len > INT_MAX - need) return CharacterEncodingResult_InsufficientLength;
        len += need;
    }
    *pOutLength = len;
    return CharacterEncodingResult_Success;
}

// pSrc termina en 0; la salida también, y dstLength (en bytes) cuenta el terminador.
// En error deja en pOutDst el prefijo convertido, terminado: los llamadores del juego
// (main+0x9a5ca0, main+0x9a5e10) no miran el resultado.
CharacterEncodingResult ConvertStringUtf16NativeToUtf8(char* pOutDst, int dstLength, const uint16_t* pSrc) {
    if (dstLength <= 0) return CharacterEncodingResult_InsufficientLength;
    int o = 0;  // siempre < dstLength
    for (size_t i = 0; pSrc[i];) {
        uint32_t cp;
        if (!decode_utf16(pSrc, i, cp)) {
            pOutDst[o] = 0;
            return CharacterEncodingResult_InvalidFormat;
        }
        int need = utf8_units(cp);
        if (need >= dstLength - o) {
            pOutDst[o] = 0;
            return CharacterEncodingResult_InsufficientLength;
        }
        if (need == 1) {
            pOutDst[o++] = static_cast<char>(cp);
        } else {
            static const unsigned char lead[] = {0, 0, 0xC0, 0xE0, 0xF0};
            for (int k = need - 1; k >= 0; k--) {
                uint32_t bits = (cp >> (6 * k)) & 0x3F;
                pOutDst[o++] = static_cast<char>(k == need - 1 ? lead[need] | (cp >> (6 * k)) : 0x80 | bits);
            }
        }
    }
    pOutDst[o] = 0;
    return CharacterEncodingResult_Success;
}

}  // namespace nn::util
