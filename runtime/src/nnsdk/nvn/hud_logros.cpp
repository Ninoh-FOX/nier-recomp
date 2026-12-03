// Ver hud_logros.h.
#include "nnsdk/nvn/hud_logros.h"

#include <pthread.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <dlfcn.h>
#include <jni.h>
#include <sys/system_properties.h>
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "nnsdk/host.h"
#include "nnsdk/logros.h"
#include "nnsdk/logros_datos.h"
#include "nnsdk/nvn/nvn.h"
#include "nnsdk/rutas.h"
#include "nnsdk/runtime.h"

namespace nvn::hud_logros {
namespace {

constexpr int kIds = logros::kIds;

// --- Aspecto: medidas en píxeles de la imagen del juego (1920x1080) y colores sacados de sus menús.
constexpr int kBaseW = 1920, kBaseH = 1080;
// El botón, debajo de la pestaña SISTEMA (x 1645..1860, y 38..85 en el menú de pausa), pasada la línea y la fila de
// puntos que hay bajo las pestañas (y 108..135).
constexpr int kButtonX = 1645, kButtonY = 144, kButtonW = 215, kButtonH = 48;  // bajo la fila de puntos
// La tarjeta del aviso, centrada arriba.
constexpr int kCardW = 780, kCardH = 128, kCardY = 36;
constexpr int64_t kCardNs = 5'000'000'000, kCardSlideNs = 300'000'000;
// La pantalla: cabecera, lista y barra de ayuda abajo (como la de los menús del juego). Cada fila: título, descripción y
// la línea de la fecha (o del estado), a estas alturas desde su borde de arriba.
constexpr int kTitleY = 12, kDescY = 60, kLine2Y = 126;
constexpr int kListX = 120, kListW = 1680, kListY = 170, kListBottom = 960, kRowH = 140, kRowGap = 8;
constexpr int kRowPitch = kRowH + kRowGap;
constexpr int kListIcon = kRowH;  // lado del icono en la lista: todo el alto de la fila (los del juego miden 256)
constexpr int kBarY = 990, kBarH = 56;
constexpr int kBackW = 260;  // el botón «ATRÁS» a la derecha de la barra

struct Rgb {
    uint8_t r, g, b;
};
constexpr Rgb kBack{196, 191, 167};    // fondo de los menús
constexpr Rgb kTab{180, 175, 155};     // pestaña / fila
constexpr Rgb kTabLocked{168, 163, 144};
// Filas de la lista como las opciones de los menús del juego (medido en el menú de pausa, 1920x1080): sin elegir, relleno
// claro y texto oscuro; la elegida, relleno oscuro con una línea arriba y otra abajo, texto claro y la flecha a la izquierda.
constexpr Rgb kRowOff{177, 172, 151};
constexpr Rgb kRowOn{73, 70, 61};
constexpr Rgb kTextOn{214, 209, 186};
constexpr Rgb kTextOnDim{165, 161, 142};
constexpr Rgb kInk{67, 64, 57};        // texto y cuadros oscuros
constexpr Rgb kInkDim{116, 112, 98};
constexpr Rgb kLine{150, 146, 128};
constexpr Rgb kCard{55, 54, 45};       // la tarjeta del aviso (como la pestaña elegida)
constexpr Rgb kCardText{218, 214, 196};
constexpr Rgb kCardDim{160, 156, 138};

// Textos propios del port en los 11 idiomas del juego (el orden de su menú).
struct Strings {
    const char *title, *unlocked, *got, *locked, *reveal, *back;
};
constexpr Strings kStrings[logros::kLanguages] = {
    {"実績", "実績解除", "獲得:", "未獲得", "タップでタイトルと説明を表示", "戻る"},
    {"ACHIEVEMENTS", "ACHIEVEMENT UNLOCKED", "Unlocked:", "Locked", "Tap to show the title and description", "BACK"},
    {"SUCCÈS", "SUCCÈS DÉBLOQUÉ", "Obtenu :", "Verrouillé", "Touchez pour voir le titre et la description", "RETOUR"},
    {"OBIETTIVI", "OBIETTIVO SBLOCCATO", "Ottenuto:", "Bloccato", "Tocca per vedere titolo e descrizione", "INDIETRO"},
    {"ERFOLGE", "ERFOLG FREIGESCHALTET", "Erhalten:", "Gesperrt", "Tippen, um Titel und Beschreibung zu sehen", "ZURÜCK"},
    {"LOGROS", "LOGRO DESBLOQUEADO", "Conseguido:", "Bloqueado", "Toca para ver el título y la descripción", "ATRÁS"},
    {"ДОСТИЖЕНИЯ", "ДОСТИЖЕНИЕ ПОЛУЧЕНО", "Получено:", "Не получено", "Коснитесь, чтобы увидеть название и описание", "НАЗАД"},
    {"PRESTATIES", "PRESTATIE BEHAALD", "Behaald:", "Vergrendeld", "Tik om titel en beschrijving te zien", "TERUG"},
    {"成就", "成就解锁", "获得：", "未解锁", "点击查看标题和说明", "返回"},
    {"成就", "成就解鎖", "獲得：", "未解鎖", "點擊查看標題和說明", "返回"},
    {"업적", "업적 달성", "획득:", "미달성", "눌러서 제목과 설명 보기", "뒤로"},
};

// Idioma: el de los textos del juego; si aún no se sabe, español o inglés según el sistema.
int system_language() {
#ifdef __ANDROID__
    char value[PROP_VALUE_MAX] = "";
    if (__system_property_get("persist.sys.locale", value) <= 0) __system_property_get("ro.product.locale", value);
    return value[0] == 'e' && value[1] == 's' ? 5 : 1;
#else
    return 5;
#endif
}

// Una imagen RGBA8 (R, G, B, A en ese orden) y una máscara de texto (solo alfa).
struct Image {
    int w = 0, h = 0;
    std::vector<uint8_t> px;
    void init(int width, int height, Rgb c) {
        w = width, h = height;
        px.assign(size_t(w) * h * 4, 255);
        for (size_t k = 0; k < size_t(w) * h; k++) px[4 * k] = c.r, px[4 * k + 1] = c.g, px[4 * k + 2] = c.b;
    }
    void rect(int x0, int y0, int rw, int rh, Rgb c) {
        for (int y = std::max(0, y0); y < std::min(h, y0 + rh); y++)
            for (int x = std::max(0, x0); x < std::min(w, x0 + rw); x++) {
                uint8_t* p = &px[(size_t(y) * w + x) * 4];
                p[0] = c.r, p[1] = c.g, p[2] = c.b, p[3] = 255;
            }
    }
};
struct Mask {
    int w = 0, h = 0, baseline = 0;
    std::vector<uint8_t> a;
};

// Mezcla una máscara con color en (x, y = arriba de la caja), recortada a [clip_y0, clip_y1).
void blend(Image& dst, const Mask& m, int x, int y, Rgb c, int clip_y0 = 0, int clip_y1 = 1 << 30) {
    for (int my = 0; my < m.h; my++) {
        const int dy = y + my;
        if (dy < std::max(0, clip_y0) || dy >= std::min(dst.h, clip_y1)) continue;
        for (int mx = 0; mx < m.w; mx++) {
            const int dx = x + mx;
            if (dx < 0 || dx >= dst.w) continue;
            const int a = m.a[size_t(my) * m.w + mx];
            if (!a) continue;
            uint8_t* p = &dst.px[(size_t(dy) * dst.w + dx) * 4];
            p[0] = uint8_t((c.r * a + p[0] * (255 - a)) / 255);
            p[1] = uint8_t((c.g * a + p[1] * (255 - a)) / 255);
            p[2] = uint8_t((c.b * a + p[2] * (255 - a)) / 255);
        }
    }
}
// Un icono RGBA (con alfa) sobre la imagen.
void blit_icon(Image& dst, const Image& icon, int x, int y, int clip_y0 = 0, int clip_y1 = 1 << 30) {
    for (int iy = 0; iy < icon.h; iy++) {
        const int dy = y + iy;
        if (dy < std::max(0, clip_y0) || dy >= std::min(dst.h, clip_y1)) continue;
        for (int ix = 0; ix < icon.w; ix++) {
            const int dx = x + ix;
            if (dx < 0 || dx >= dst.w) continue;
            const uint8_t* s = &icon.px[(size_t(iy) * icon.w + ix) * 4];
            uint8_t* p = &dst.px[(size_t(dy) * dst.w + dx) * 4];
            const int a = s[3];
            for (int ch = 0; ch < 3; ch++) p[ch] = uint8_t((s[ch] * a + p[ch] * (255 - a)) / 255);
        }
    }
}
// Los iconos del juego ocupan la esquina de arriba a la izquierda de su textura (200x200, alguno 240x240, de 256x256) y
// el resto es transparente: se recorta el cuadrado que va de (0, 0) a lo último visible.
std::vector<uint8_t> crop_icon(const std::vector<uint8_t>& rgba) {
    const int n = static_cast<int>(logros::kIconSize);
    int side = 0;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
            if (rgba[(size_t(y) * n + x) * 4 + 3] > 16) side = std::max(side, std::max(x, y) + 1);
    if (side < 16) side = n;  // vacío o raro: entero
    std::vector<uint8_t> out(size_t(side) * side * 4);
    for (int y = 0; y < side; y++) memcpy(&out[size_t(y) * side * 4], &rgba[size_t(y) * n * 4], size_t(side) * 4);
    return out;
}

// Reescala un icono (caja: media de los píxeles que caen en cada uno; los iconos solo se achican).
Image resize(const std::vector<uint8_t>& src, int sw, int sh, int dw, int dh) {
    Image out;
    out.w = dw, out.h = dh;
    out.px.assign(size_t(dw) * dh * 4, 0);
    for (int y = 0; y < dh; y++)
        for (int x = 0; x < dw; x++) {
            const int x0 = x * sw / dw, x1 = std::max(x0 + 1, (x + 1) * sw / dw);
            const int y0 = y * sh / dh, y1 = std::max(y0 + 1, (y + 1) * sh / dh);
            uint32_t acc[4] = {}, n = 0;
            for (int yy = y0; yy < y1; yy++)
                for (int xx = x0; xx < x1; xx++, n++)
                    for (int ch = 0; ch < 4; ch++) acc[ch] += src[(size_t(yy) * sw + xx) * 4 + ch];
            for (int ch = 0; ch < 4; ch++) out.px[(size_t(y) * dw + x) * 4 + ch] = uint8_t(acc[ch] / n);
        }
    return out;
}

#ifdef __ANDROID__
// --- Texto con el Canvas de Android (por JNI, desde el hilo de los logros).
JavaVM* java_vm() {
    static JavaVM* const vm = []() -> JavaVM* {
        using Fn = jint (*)(JavaVM**, jsize, jsize*);
        void* lib = dlopen("libnativehelper.so", RTLD_NOW);
        auto fn = lib ? reinterpret_cast<Fn>(dlsym(lib, "JNI_GetCreatedJavaVMs")) : nullptr;
        JavaVM* v = nullptr;
        jsize n = 0;
        return fn && fn(&v, 1, &n) == JNI_OK && n > 0 ? v : nullptr;
    }();
    return vm;
}

class Text {
public:
    bool init() {
        JavaVM* vm = java_vm();
        if (!vm) return false;
        JavaVMAttachArgs args{JNI_VERSION_1_6, "logros-ui", nullptr};
        if (vm->AttachCurrentThread(&env_, &args) != JNI_OK) return env_ = nullptr, false;
        paint_class_ = global(env_->FindClass("android/graphics/Paint"));
        bitmap_class_ = global(env_->FindClass("android/graphics/Bitmap"));
        canvas_class_ = global(env_->FindClass("android/graphics/Canvas"));
        jclass config_class = env_->FindClass("android/graphics/Bitmap$Config");
        jclass typeface_class = env_->FindClass("android/graphics/Typeface");
        if (failed() || !paint_class_ || !bitmap_class_ || !canvas_class_ || !config_class || !typeface_class) return false;
        alpha8_ = global(env_->GetStaticObjectField(config_class, env_->GetStaticFieldID(config_class, "ALPHA_8", "Landroid/graphics/Bitmap$Config;")));
        jmethodID create = env_->GetStaticMethodID(typeface_class, "create", "(Ljava/lang/String;I)Landroid/graphics/Typeface;");
        regular_ = global(env_->CallStaticObjectMethod(typeface_class, create, env_->NewStringUTF("sans-serif"), 0));
        bold_ = global(env_->CallStaticObjectMethod(typeface_class, create, env_->NewStringUTF("sans-serif-medium"), 0));
        paint_init_ = env_->GetMethodID(paint_class_, "<init>", "(I)V");
        set_size_ = env_->GetMethodID(paint_class_, "setTextSize", "(F)V");
        set_typeface_ = env_->GetMethodID(paint_class_, "setTypeface", "(Landroid/graphics/Typeface;)Landroid/graphics/Typeface;");
        set_spacing_ = env_->GetMethodID(paint_class_, "setLetterSpacing", "(F)V");
        measure_ = env_->GetMethodID(paint_class_, "measureText", "(Ljava/lang/String;)F");
        ascent_ = env_->GetMethodID(paint_class_, "ascent", "()F");
        descent_ = env_->GetMethodID(paint_class_, "descent", "()F");
        create_bitmap_ = env_->GetStaticMethodID(bitmap_class_, "createBitmap", "(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;");
        row_bytes_ = env_->GetMethodID(bitmap_class_, "getRowBytes", "()I");
        copy_pixels_ = env_->GetMethodID(bitmap_class_, "copyPixelsToBuffer", "(Ljava/nio/Buffer;)V");
        recycle_ = env_->GetMethodID(bitmap_class_, "recycle", "()V");
        canvas_init_ = env_->GetMethodID(canvas_class_, "<init>", "(Landroid/graphics/Bitmap;)V");
        draw_text_ = env_->GetMethodID(canvas_class_, "drawText", "(Ljava/lang/String;FFLandroid/graphics/Paint;)V");
        return !failed() && alpha8_ && regular_ && bold_;
    }
    ~Text() {
        if (env_) java_vm()->DetachCurrentThread();
    }
    // Ancho en píxeles de un texto de una línea a ese tamaño (-1 si no se pudo medir).
    float measure(const std::string& utf8, float size) {
        float width = -1;
        if (!env_ || utf8.empty() || env_->PushLocalFrame(8) != JNI_OK) return failed(), width;
        jobject paint = env_->NewObject(paint_class_, paint_init_, 1 /* ANTI_ALIAS_FLAG */);
        jstring s = env_->NewStringUTF(utf8.c_str());
        if (!failed() && paint && s) {
            env_->CallVoidMethod(paint, set_size_, size);
            env_->CallObjectMethod(paint, set_typeface_, regular_);
            width = env_->CallFloatMethod(paint, measure_, s);
            if (failed()) width = -1;
        }
        env_->PopLocalFrame(nullptr);
        return width;
    }
    // La máscara de un texto de una línea: alto = ascenso + descenso; recortado a max_w.
    Mask render(const std::string& utf8, float size, bool bold, float spacing, int max_w) {
        Mask m;
        if (!env_ || utf8.empty() || env_->PushLocalFrame(32) != JNI_OK) return failed(), m;
        jobject paint = env_->NewObject(paint_class_, paint_init_, 1 /* ANTI_ALIAS_FLAG */);
        jstring s = env_->NewStringUTF(utf8.c_str());
        if (!failed() && paint && s) {
            env_->CallVoidMethod(paint, set_size_, size);
            env_->CallObjectMethod(paint, set_typeface_, bold ? bold_ : regular_);
            if (spacing > 0) env_->CallVoidMethod(paint, set_spacing_, spacing);
            const float width = env_->CallFloatMethod(paint, measure_, s);
            const float ascent = env_->CallFloatMethod(paint, ascent_), descent = env_->CallFloatMethod(paint, descent_);
            m.w = std::clamp(static_cast<int>(std::ceil(width)) + 2, 1, std::max(1, max_w));
            m.h = std::max(1, static_cast<int>(std::ceil(descent - ascent)) + 2);
            m.baseline = static_cast<int>(std::ceil(-ascent)) + 1;
            jobject bitmap = env_->CallStaticObjectMethod(bitmap_class_, create_bitmap_, m.w, m.h, alpha8_);
            if (!failed() && bitmap) {
                jobject canvas = env_->NewObject(canvas_class_, canvas_init_, bitmap);
                if (!failed() && canvas) env_->CallVoidMethod(canvas, draw_text_, s, 1.0f, static_cast<float>(m.baseline), paint);
                const int stride = env_->CallIntMethod(bitmap, row_bytes_);
                std::vector<uint8_t> raw(size_t(stride) * m.h);
                jobject buffer = env_->NewDirectByteBuffer(raw.data(), static_cast<jlong>(raw.size()));
                if (!failed() && buffer && stride >= m.w) {
                    env_->CallVoidMethod(bitmap, copy_pixels_, buffer);
                    if (!failed()) {
                        m.a.resize(size_t(m.w) * m.h);
                        for (int y = 0; y < m.h; y++) memcpy(&m.a[size_t(y) * m.w], &raw[size_t(y) * stride], m.w);
                    }
                }
                env_->CallVoidMethod(bitmap, recycle_);
                failed();
            }
        }
        env_->PopLocalFrame(nullptr);
        if (m.a.empty()) m = Mask{};
        return m;
    }

private:
    jclass global(jclass c) { return c ? static_cast<jclass>(env_->NewGlobalRef(c)) : nullptr; }
    jobject global(jobject o) { return o ? env_->NewGlobalRef(o) : nullptr; }
    bool failed() {
        if (!env_ || !env_->ExceptionCheck()) return false;
        env_->ExceptionDescribe();
        env_->ExceptionClear();
        return true;
    }
    JNIEnv* env_ = nullptr;
    jclass paint_class_ = nullptr, bitmap_class_ = nullptr, canvas_class_ = nullptr;
    jobject alpha8_ = nullptr, regular_ = nullptr, bold_ = nullptr;
    jmethodID paint_init_{}, set_size_{}, set_typeface_{}, set_spacing_{}, measure_{}, ascent_{}, descent_{};
    jmethodID create_bitmap_{}, row_bytes_{}, copy_pixels_{}, recycle_{}, canvas_init_{}, draw_text_{};
};
#else
class Text {
public:
    bool init() { return false; }
    float measure(const std::string&, float) { return -1; }
    Mask render(const std::string&, float, bool, float, int) { return {}; }
};
#endif

// --- Lo que se pide al hilo de los logros y lo que devuelve (con g.m).
struct Request {
    int extent_w = 0, extent_h = 0;
    bool screen = false;  // la pantalla abierta: hay que componerla
    int scroll = 0;       // en píxeles de 1920x1080, desde el principio de la lista
    uint64_t reveal = 0;  // los bloqueados cuyo título y descripción se enseñan (bit por id)
    int selected = 0;     // la fila elegida
    int card = -1;        // id del aviso que hay que preparar
};
struct Output {
    std::shared_ptr<const Image> button, screen, card;
    uint64_t button_version = 0, screen_version = 0, card_version = 0;
    int card_id = -1;
};
struct Shared {
    std::mutex m;
    std::condition_variable wake;
    Request req;
    Output out;
    bool started = false;
} g;

// El hilo de los logros: carga títulos e iconos (y los recarga si cambia el idioma) y compone las tres imágenes.
class Worker {
public:
    void run() {
        const bool have_text = text_.init();
        if (!have_text) NVN_LOG("logros: sin Canvas de Android para el texto\n");
        Request done{};
        uint64_t done_unlocked = ~0ull;
        bool first = true;
        for (;;) {
            Request r;
            {
                std::unique_lock lock(g.m);
                g.wake.wait_for(lock, std::chrono::milliseconds(first ? 0 : 200));
                r = g.req;
            }
            first = false;
            if (!r.extent_w || !r.extent_h) continue;
            int lang = logros::language();
            if (lang < 0) lang = system_language();
            const bool relayout = lang != lang_ || r.extent_w != w_ || r.extent_h != h_;
            if (relayout) {
                lang_ = lang, w_ = r.extent_w, h_ = r.extent_h;
                sx_ = float(w_) / kBaseW, sy_ = float(h_) / kBaseH, s_ = std::min(sx_, sy_);
                load_resources();
                publish_button();
                done = Request{};
                done_unlocked = ~0ull;
            }
            const uint64_t unlocked = unlocked_signature();
            if (r.screen && (relayout || !done.screen || r.scroll != done.scroll || r.reveal != done.reveal ||
                             r.selected != done.selected || unlocked != done_unlocked)) {
                publish_screen(r.scroll, r.reveal, r.selected);
                done_unlocked = unlocked;
            }
            if (r.card >= 0 && (relayout || r.card != done.card)) publish_card(r.card);
            done = r;
        }
    }

private:
    int X(int v) const { return static_cast<int>(std::lround(v * sx_)); }
    int Y(int v) const { return static_cast<int>(std::lround(v * sy_)); }
    int S(int v) const { return std::max(1, static_cast<int>(std::lround(v * s_))); }
    const Strings& str() const { return kStrings[lang_]; }
    // Donde empieza el texto de una fila (tras el icono) y cuánto puede ocupar sin llegar al número de la derecha.
    int row_text_x() const { return X(kListX) + S(kListIcon) + S(28); }
    int title_max_w() const { return std::max(1, X(kListX + kListW) - S(110) - row_text_x()); }
    static uint64_t unlocked_signature() {
        uint64_t sig = 0;
        for (int id = 0; id < kIds; id++)
            if (logros::unlocked_at(id)) sig |= 1ull << id;
        return sig;
    }

    void load_resources() {
        const std::string romfs = rutas::get().romfs;
        std::string error;
        if (!logros::load_titles(romfs, lang_, &titles_, &error)) {
            NVN_LOG("logros: sin títulos del juego (%s)\n", error.c_str());
            titles_.assign(kIds, "");
        }
        for (int id = 0; id < kIds; id++)
            if (titles_[id].empty()) titles_[id] = "#" + std::to_string(id + 1);
        // Iconos: una vez (no dependen del idioma), a su tamaño en la lista y en la tarjeta.
        if (raw_icons_.empty()) {
            raw_icons_.resize(kIds + 1);
            int missing = 0;
            for (int k = 0; k <= kIds; k++)
                if (!logros::load_icon(romfs, k < kIds ? k + 1 : 99, &raw_icons_[k], &error)) {
                    raw_icons_[k].clear();
                    if (!missing++) NVN_LOG("logros: sin icono %d (%s)\n", k < kIds ? k + 1 : 99, error.c_str());
                }
            if (missing) NVN_LOG("logros: %d iconos sin leer: se dibuja uno genérico\n", missing);
        }
        icon_list_.assign(kIds + 1, Image{});
        icon_card_.assign(kIds + 1, Image{});
        const int list = S(kListIcon), card = S(104);
        for (int k = 0; k <= kIds; k++) {
            if (raw_icons_[k].empty()) continue;
            const std::vector<uint8_t> drawn = crop_icon(raw_icons_[k]);
            const int side = static_cast<int>(std::lround(std::sqrt(drawn.size() / 4)));
            icon_list_[k] = resize(drawn, side, side, list, list);
            icon_card_[k] = resize(drawn, side, side, card, card);
        }
        // Textos ya rasterizados.
        title_masks_.assign(kIds, Mask{});
        desc_masks_.assign(kIds, Mask{});
        card_titles_.assign(kIds, Mask{});
        for (int id = 0; id < kIds; id++) {
            title_masks_[id] = text_.render(titles_[id], S(36), false, 0, title_max_w());
            // Una línea; si no cabe (pantallas estrechas, frases largas), con letra más pequeña antes que recortada.
            const std::string desc = logros::description(lang_, id);
            int size = S(27);
            for (float w; size > S(20) && (w = text_.measure(desc, size)) > 0 && w + 2 > title_max_w();) size--;
            desc_masks_[id] = text_.render(desc, size, false, 0, title_max_w());
            card_titles_[id] = text_.render(titles_[id], S(34), false, 0, S(kCardW) - S(170));
        }
        hidden_mask_ = text_.render("????", S(36), false, 0.1f, title_max_w());
        header_ = text_.render(str().title, S(58), false, 0.12f, X(kListW));
        button_label_ = text_.render(str().title, S(26), false, 0.12f, S(kButtonW) - S(60));
        card_label_ = text_.render(str().unlocked, S(22), true, 0.1f, S(kCardW) - S(170));
        locked_ = text_.render(str().locked, S(24), false, 0, X(kListW));
        reveal_ = text_.render(str().reveal, S(24), false, 0, X(kListW));
        got_ = text_.render(str().got, S(24), false, 0, X(kListW));
        back_ = text_.render(str().back, S(28), false, 0.1f, X(kBackW));
        digits_.clear();
        for (const char* d : {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "/", ":", " "})
            digits_.push_back(text_.render(d, S(24), false, 0, X(200)));
        big_digits_.clear();
        for (const char* d : {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "/", ":", " "})
            big_digits_.push_back(text_.render(d, S(34), false, 0, X(200)));
        NVN_LOG("logros: recursos listos (idioma %d, %dx%d)\n", lang_, w_, h_);
    }

    // Un texto hecho de cifras ya rasterizadas (las fechas y el contador).
    int draw_digits(Image& dst, const std::string& s, int x, int y_baseline, Rgb c, bool big, int clip0 = 0, int clip1 = 1 << 30) {
        const std::vector<Mask>& set = big ? big_digits_ : digits_;
        for (char ch : s) {
            const char* order = "0123456789/: ";
            const char* p = strchr(order, ch);
            if (!p || set.empty()) continue;
            const Mask& m = set[p - order];
            blend(dst, m, x, y_baseline - m.baseline, c, clip0, clip1);
            x += m.w - 2;
        }
        return x;
    }
    // El cuadro de un icono: el del juego o, si falta, un marco con un rombo.
    void draw_icon(Image& dst, const Image& icon, int x, int y, int size, bool dim, int clip0, int clip1) {
        if (!icon.px.empty()) {
            blit_icon(dst, icon, x, y, clip0, clip1);
        } else {
            Image box;
            box.init(size, size, dim ? kTabLocked : kInk);
            box.rect(size / 6, size / 6, size - size / 3, size - size / 3, kBack);
            blit_icon(dst, box, x, y, clip0, clip1);
        }
    }
    static std::string date(int64_t t, int lang) {
        const time_t tt = static_cast<time_t>(t);
        tm local{};
        localtime_r(&tt, &local);
        char buf[32];
        if (lang == 0 || lang >= 8)  // japonés, chino y coreano: año primero
            strftime(buf, sizeof buf, "%Y/%m/%d %H:%M", &local);
        else
            strftime(buf, sizeof buf, "%d/%m/%Y %H:%M", &local);
        return buf;
    }

    void publish_button() {
        auto img = std::make_shared<Image>();
        const int w = S(kButtonW), h = S(kButtonH);
        img->init(w, h, kTab);
        // Como las pestañas: un cuadro oscuro con un dibujo claro a la izquierda y el nombre en oscuro.
        const int box = h - S(14), bx = S(8), by = (h - box) / 2;
        img->rect(bx, by, box, box, kInk);
        // Una copa sencilla dentro del cuadro.
        const int u = std::max(1, box / 8);
        img->rect(bx + 2 * u, by + 2 * u, 4 * u, 2 * u, kBack);
        img->rect(bx + 3 * u, by + 4 * u, 2 * u, u, kBack);
        img->rect(bx + 7 * u / 2, by + 5 * u, u, u, kBack);
        img->rect(bx + 5 * u / 2, by + 6 * u, 3 * u, u, kBack);
        if (!button_label_.a.empty())
            blend(*img, button_label_, bx + box + S(10), (h - button_label_.h) / 2, kInk);
        std::lock_guard lock(g.m);
        g.out.button = img;
        g.out.button_version++;
    }

    void publish_card(int id) {
        auto img = std::make_shared<Image>();
        const int w = S(kCardW), h = S(kCardH);
        img->init(w, h, kCard);
        // Un filete claro dentro del borde, como las ventanas del juego.
        const int e = S(4);
        img->rect(e, e, w - 2 * e, S(2), kCardDim);
        img->rect(e, h - e - S(2), w - 2 * e, S(2), kCardDim);
        const int icon = S(104), ix = S(14), iy = (h - icon) / 2;
        draw_icon(*img, icon_card_[id], ix, iy, icon, false, 0, h);
        const int tx = ix + icon + S(22);
        if (!card_label_.a.empty()) blend(*img, card_label_, tx, S(24), kCardDim);
        if (!card_titles_[id].a.empty()) blend(*img, card_titles_[id], tx, S(58), kCardText);
        std::lock_guard lock(g.m);
        g.out.card = img;
        g.out.card_id = id;
        g.out.card_version++;
    }

    void publish_screen(int scroll, uint64_t reveal, int selected) {
        auto img = std::make_shared<Image>();
        img->init(w_, h_, kBack);
        Image& d = *img;
        // Cabecera: el nombre grande a la izquierda (como «MAPA» o «SISTEMA») y el contador a la derecha.
        if (!header_.a.empty()) blend(d, header_, X(60), Y(60), kInk);
        const std::string count = std::to_string(logros::unlocked_count()) + " / " + std::to_string(kIds);
        {
            int width = 0;
            for (char ch : count) {
                const char* order = "0123456789/: ";
                if (const char* p = strchr(order, ch); p && !big_digits_.empty()) width += big_digits_[p - order].w - 2;
            }
            draw_digits(d, count, X(kListX + kListW) - width, Y(118), kInk, true);
        }
        d.rect(X(60), Y(140), X(1800), std::max(1, Y(2)), kLine);
        // La lista, recortada a su zona.
        const int clip0 = Y(kListY), clip1 = Y(kListBottom);
        for (int id = 0; id < kIds; id++) {
            const int top = kListY + id * kRowPitch - scroll;
            if (top + kRowH <= kListY || top >= kListBottom) continue;
            const int y = Y(top);
            const int64_t at = logros::unlocked_at(id);
            const bool shown = at || (reveal >> id & 1);
            const bool on = id == selected;
            const Rgb ink = on ? (at ? kTextOn : kTextOnDim) : (at ? kInk : kInkDim), dim = on ? kTextOnDim : kInkDim;
            // Fondo de la fila; la elegida con sus líneas arriba y abajo (en el hueco entre filas) y la flecha.
            for (int yy = std::max(y, clip0); yy < std::min(y + Y(kRowH), clip1); yy++)
                d.rect(X(kListX), yy, X(kListW), 1, on ? kRowOn : kRowOff);
            if (on) {
                const int t = std::max(1, Y(2));
                for (int ly : {y - Y(5), y + Y(kRowH) + Y(3)})
                    if (ly >= clip0 && ly + t <= clip1) d.rect(X(kListX), ly, X(kListW), t, kRowOn);
                // La flecha de los menús: un rombo y dos puntos («◆:»), centrada en la fila.
                const int cy = y + Y(kRowH) / 2, cx = X(84), hw = S(18), hh = S(9);
                for (int dy = -hh; dy <= hh; dy++) {
                    const int half = hw * (hh - std::abs(dy)) / hh;
                    if (cy + dy >= clip0 && cy + dy < clip1) d.rect(cx - half, cy + dy, 2 * half + 1, 1, kRowOn);
                }
                const int dot = std::max(2, S(4));
                for (int oy : {-S(7), S(7) - dot})
                    if (cy + oy >= clip0 && cy + oy + dot <= clip1) d.rect(cx + hw + S(5), cy + oy, dot, dot, kRowOn);
            }
            const int icon = S(kListIcon), iy = y + (Y(kRowH) - icon) / 2;
            draw_icon(d, icon_list_[at ? id : kIds], X(kListX), iy, icon, !at, clip0, clip1);
            const int tx = row_text_x();
            const Mask& title = shown ? title_masks_[id] : hidden_mask_;
            if (!title.a.empty()) blend(d, title, tx, y + Y(kTitleY), ink, clip0, clip1);
            // La descripción, con la misma regla que el título (la de uno sin conseguir puede destripar la historia).
            if (shown && !desc_masks_[id].a.empty()) blend(d, desc_masks_[id], tx, y + Y(kDescY), dim, clip0, clip1);
            const int line2 = y + Y(kLine2Y);
            if (at) {
                int x = tx;
                if (!got_.a.empty()) blend(d, got_, x, line2 - got_.baseline, dim, clip0, clip1), x += got_.w + S(8);
                draw_digits(d, date(at, lang_), x, line2, dim, false, clip0, clip1);
            } else {
                const Mask& hint = shown ? locked_ : reveal_;
                if (!hint.a.empty()) blend(d, hint, tx, line2 - hint.baseline, dim, clip0, clip1);
            }
            // Número del logro a la derecha, pequeño.
            draw_digits(d, std::to_string(id + 1), X(kListX + kListW) - S(70), y + Y(kRowH / 2 + 8), dim, false, clip0, clip1);
        }
        // Barra de desplazamiento.
        const int content = kIds * kRowPitch - kRowGap, view = kListBottom - kListY;
        if (content > view) {
            const int bar_h = std::max(Y(40), Y(view) * view / content);
            const int bar_y = Y(kListY) + (Y(view) - bar_h) * scroll / (content - view);
            d.rect(X(kListX + kListW + 18), Y(kListY), std::max(1, X(4)), Y(view), kLine);
            d.rect(X(kListX + kListW + 14), bar_y, std::max(2, X(12)), bar_h, kInk);
        }
        // Barra de ayuda abajo, como la de los menús, con «ATRÁS» táctil a la derecha.
        d.rect(X(40), Y(kBarY), X(1840), Y(kBarH), kTab);
        d.rect(X(40), Y(kBarY), std::max(2, X(8)), Y(kBarH), kInk);
        const int bx = X(40 + 1840) - X(kBackW);
        d.rect(bx, Y(kBarY), X(kBackW), Y(kBarH), kInk);
        if (!back_.a.empty()) blend(d, back_, bx + (X(kBackW) - back_.w) / 2, Y(kBarY) + (Y(kBarH) - back_.h) / 2, kBack);
        std::lock_guard lock(g.m);
        g.out.screen = img;
        g.out.screen_version++;
    }

    Text text_;
    int lang_ = -1, w_ = 0, h_ = 0;
    float sx_ = 1, sy_ = 1, s_ = 1;
    std::vector<std::string> titles_;
    std::vector<std::vector<uint8_t>> raw_icons_;
    std::vector<Image> icon_list_, icon_card_;
    std::vector<Mask> title_masks_, desc_masks_, card_titles_, digits_, big_digits_;
    Mask hidden_mask_, header_, button_label_, card_label_, locked_, reveal_, got_, back_;
};

void start_worker() {
    std::lock_guard lock(g.m);
    if (g.started) return;
    g.started = true;
    std::thread([] {
        pthread_setname_np(pthread_self(), "logros-ui");
        Worker w;
        w.run();
    }).detach();
}

// --- Lado del hilo que presenta: buffers de la GPU con lo último que compuso el hilo de los logros.
uint32_t find_memory(uint32_t bits, VkMemoryPropertyFlags props) {
    const VkPhysicalDeviceMemoryProperties& m = vk()->memory;
    for (uint32_t k = 0; k < m.memoryTypeCount; k++)
        if ((bits & (1u << k)) && (m.memoryTypes[k].propertyFlags & props) == props) return k;
    return UINT32_MAX;
}

// Barrera de la imagen de la pantalla entre copias (lo escrito o leído antes, visible y terminado para la siguiente).
void transfer_barrier(VkCommandBuffer cmd, VkImage image) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT;
    b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT;
    b.oldLayout = b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
}

// Una imagen en buffers de la GPU, en un anillo. Cada hueco apunta los fences de los envíos que lo copiaron (el del
// presentador y los de LSFG, que se reinician y se reutilizan): solo se rellena o se destruye cuando todos están señalados
// (sin esperar: si ninguno está libre, sigue la versión anterior y se prueba en el frame siguiente).
class GpuImage {
public:
    // Sube la imagen si es una versión nueva y hay un hueco libre.
    void update(const std::shared_ptr<const Image>& img, uint64_t version) {
        if (!img || version == version_) return;
        const VkDeviceSize size = VkDeviceSize(img->w) * img->h * 4;
        for (int k = 1; k < kSlots; k++) {
            const int index = (current_ + k) % kSlots;
            Slot& s = slots_[index];
            if (!idle(s)) continue;
            if (s.size < size && !create(s, size)) return;
            memcpy(s.data, img->px.data(), size_t(size));
            current_ = index, w_ = img->w, h_ = img->h, version_ = version;
            return;
        }
    }
    // Copia la imagen (o la parte visible) a (x, y) de la imagen de la pantalla, en el envío que señalará done.
    bool copy(VkCommandBuffer cmd, VkImage image, VkExtent2D extent, int x, int y, VkFence done) {
        if (!ready()) return false;
        const int x0 = std::max(0, x), y0 = std::max(0, y);
        const int x1 = std::min<int>(extent.width, x + w_), y1 = std::min<int>(extent.height, y + h_);
        if (x1 <= x0 || y1 <= y0) return false;
        Slot& s = slots_[current_];
        if (!add_fence(s, done)) return false;  // sin sitio para apuntar el fence: no se copia (no pasa con 6 fences)
        VkBufferImageCopy region{};
        region.bufferOffset = (VkDeviceSize(y0 - y) * w_ + (x0 - x)) * 4;
        region.bufferRowLength = w_;
        region.bufferImageHeight = h_;
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageOffset = {x0, y0, 0};
        region.imageExtent = {uint32_t(x1 - x0), uint32_t(y1 - y0), 1};
        vkCmdCopyBufferToImage(cmd, s.buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        return true;
    }
    int width() const { return w_; }
    int height() const { return h_; }
    bool ready() const { return version_ && slots_[current_].buffer; }
    uint64_t version() const { return version_; }

private:
    static constexpr int kSlots = 4, kFences = 8;
    struct Slot {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void* data = nullptr;
        VkDeviceSize size = 0;
        VkFence fences[kFences] = {};
        int fence_count = 0;
    };
    static bool add_fence(Slot& s, VkFence f) {
        if (!f) return false;
        for (int k = 0; k < s.fence_count; k++)
            if (s.fences[k] == f) return true;
        if (s.fence_count == kFences) return false;
        s.fences[s.fence_count++] = f;
        return true;
    }
    // ¿Ningún envío que lo copió sigue en vuelo? Los señalados se olvidan.
    static bool idle(Slot& s) {
        for (int k = 0; k < s.fence_count;) {
            const VkResult r = vkGetFenceStatus(vk()->device, s.fences[k]);
            if (r == VK_SUCCESS) s.fences[k] = s.fences[--s.fence_count];
            else if (r == VK_NOT_READY) k++;
            else gpu_fatal(r, "fence de los logros");  // DEVICE_LOST: el cierre protegido de siempre
        }
        return s.fence_count == 0;
    }
    static bool create(Slot& s, VkDeviceSize size) {
        VkContext* c = vk();
        if (s.buffer) {  // más pequeño que la imagen nueva (otro tamaño de pantalla); idle(): ninguna copia lo lee
            vkDestroyBuffer(c->device, s.buffer, nullptr);
            vkFreeMemory(c->device, s.memory, nullptr);
            s = Slot{};
        }
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = size;
        bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        if (vkCreateBuffer(c->device, &bi, nullptr, &s.buffer) != VK_SUCCESS) return s = Slot{}, false;
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(c->device, s.buffer, &req);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = find_memory(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (ai.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(c->device, &ai, nullptr, &s.memory) != VK_SUCCESS ||
            vkBindBufferMemory(c->device, s.buffer, s.memory, 0) != VK_SUCCESS ||
            vkMapMemory(c->device, s.memory, 0, VK_WHOLE_SIZE, 0, &s.data) != VK_SUCCESS) {
            NVN_LOG("logros: sin buffer de %llu bytes\n", static_cast<unsigned long long>(size));
            if (s.memory) vkFreeMemory(c->device, s.memory, nullptr);
            vkDestroyBuffer(c->device, s.buffer, nullptr);
            s = Slot{};
            return false;
        }
        s.size = size;
        return true;
    }
    Slot slots_[kSlots];
    int current_ = 0, w_ = 0, h_ = 0;
    uint64_t version_ = 0;
};

// Estado del lado que presenta (y de los toques, que llegan desde el mismo hilo: Hud::gestures).
struct Ui {
    bool screen_open = false;
    int scroll = 0, drag_from_scroll = 0;
    uint64_t reveal = 0;
    int selected = 0;  // la fila elegida (cruceta o toque)
    uint32_t touch_serial = 0;   // el toque que es nuestro (0: ninguno)
    bool touch_on_button = false, touch_dragging = false;
    uint64_t last_buttons = 0;
    int64_t repeat_at = 0;
    uint32_t back_seen = 0, cancel_seen = 0;
    bool counters_seen = false;
    // El aviso en pantalla.
    int card_id = -1;
    int64_t card_start = 0;
    // El botón se dibujó en el último frame, y en qué tamaño de pantalla (solo entonces se acepta el toque).
    bool button_drawn = false;
    VkExtent2D button_extent{};
    GpuImage button, screen, card;
    bool bgra_warned = false;
} ui;

int max_scroll() { return std::max(0, kIds * kRowPitch - kRowGap - (kListBottom - kListY)); }

// Desplaza lo justo para que la fila elegida se vea entera (con sitio para sus líneas).
void show_selected() {
    const int top = ui.selected * kRowPitch, bottom = top + kRowH, view = kListBottom - kListY;
    if (top - kRowGap < ui.scroll) ui.scroll = top - kRowGap;
    if (bottom + kRowGap > ui.scroll + view) ui.scroll = bottom + kRowGap - view;
    ui.scroll = std::clamp(ui.scroll, 0, max_scroll());
}

// Enseña u oculta el título y la descripción de un logro sin conseguir (sound: con el sonido de confirmar del menú).
void toggle_reveal(int id, bool sound = true) {
    if (id < 0 || id >= kIds || logros::unlocked_at(id)) return;
    ui.reveal ^= 1ull << id;
    if (sound) logros::request_sound(logros::kSoundDecide, ui.cancel_seen);
}

// Elige otra fila, con el sonido del cursor. true si cambió.
bool select_row(int id) {
    id = std::clamp(id, 0, kIds - 1);
    if (id == ui.selected) return false;
    ui.selected = id;
    logros::request_sound(logros::kSoundCursor, ui.cancel_seen);
    return true;
}

NnsdkInput* input() { return nnsdk::host().input; }

void open_screen() {
    NnsdkInput* in = input();
    if (!in) return;
    {
        // Con el candado del loader: si la app se va a segundo plano o pierde la ventana, no se toma el mando.
        std::lock_guard lock(in->hud_mutex);
        if (!in->hud_allowed || in->hud_cancel.load() != ui.cancel_seen) return;
        uint32_t free_state = kHudFree;
        // Si aún se está devolviendo el mando de la vez anterior, se vuelve a tomar.
        if (!in->hud_captures.compare_exchange_strong(free_state, kHudModal, std::memory_order_acq_rel)) {
            uint32_t releasing = kHudReleasing;
            if (!in->hud_captures.compare_exchange_strong(releasing, kHudModal, std::memory_order_acq_rel)) return;
        }
    }
    ui.screen_open = true;
    logros::request_sound(logros::kSoundDecide, ui.cancel_seen);
    ui.last_buttons = in->buttons.load();  // lo que ya estaba pulsado no cuenta como pulsación nueva
    ui.back_seen = in->hud_back.load();
    NVN_LOG("logros: pantalla abierta\n");
}

// Cierra la pantalla; el mando vuelve al juego cuando se suelte todo (nnsdk/hid.cpp). sound: la cierra quien juega (B,
// Atrás o el botón de la barra), con el sonido de cancelar del menú.
void close_screen(bool sound = false) {
    if (!ui.screen_open) return;
    ui.screen_open = false;
    logros::request_sound(sound ? logros::kSoundCancel : logros::kSoundNone, ui.cancel_seen);
    ui.touch_serial = 0;
    if (NnsdkInput* in = input()) {
        uint32_t modal = kHudModal;
        in->hud_captures.compare_exchange_strong(modal, kHudReleasing, std::memory_order_acq_rel);
    }
    NVN_LOG("logros: pantalla cerrada\n");
}

// Rectángulo en píxeles de la pantalla de algo puesto en coordenadas de 1920x1080.
bool inside(int x, int y, VkExtent2D e, int bx, int by, int bw, int bh) {
    const float sx = float(e.width) / kBaseW, sy = float(e.height) / kBaseH;
    return x >= bx * sx && x < (bx + bw) * sx && y >= by * sy && y < (by + bh) * sy;
}

// El mando con la pantalla abierta: B cierra, la cruceta (o el stick) desplaza. Atrás de Android y las cancelaciones
// del loader (segundo plano, ventana perdida) también la cierran.
void gamepad(int64_t now) {
    NnsdkInput* in = input();
    if (!in) return;
    const uint64_t buttons = in->buttons.load();
    const uint32_t back = in->hud_back.load(std::memory_order_acquire), cancel = in->hud_cancel.load(std::memory_order_acquire);
    if (!ui.counters_seen) ui.counters_seen = true, ui.back_seen = back, ui.cancel_seen = cancel;
    if (cancel != ui.cancel_seen && !ui.screen_open) {  // segundo plano o ventana nueva: lo de antes no vale
        ui.touch_serial = 0, ui.touch_on_button = false, ui.button_drawn = false;
    }
    if (ui.screen_open) {
        // El loader ya la dio por cerrada (hud_captures ya no es kHudModal): solo queda el estado de aquí.
        if (cancel != ui.cancel_seen || in->hud_captures.load(std::memory_order_acquire) != kHudModal) {
            ui.screen_open = false;
            ui.touch_serial = 0, ui.touch_on_button = false, ui.button_drawn = false;
            NVN_LOG("logros: pantalla cerrada (segundo plano)\n");
        } else {
            const int ly = in->sticks[1].load();
            constexpr uint64_t kA = 1ull << 0, kB = 1ull << 1, kUp = 1ull << 13, kDown = 1ull << 15;
            const uint64_t pressed = buttons & ~ui.last_buttons;
            const int dir = (buttons & kUp) || ly > 20000 ? -1 : (buttons & kDown) || ly < -20000 ? 1 : 0;
            if (pressed & kB || back != ui.back_seen) {
                close_screen(true);
            } else if (pressed & kA) {
                toggle_reveal(ui.selected);
            } else if (dir && ((pressed & (kUp | kDown)) || now >= ui.repeat_at)) {
                select_row(ui.selected + dir);
                show_selected();
                ui.repeat_at = now + ((pressed & (kUp | kDown)) ? 350'000'000 : 110'000'000);
            } else if (!dir) {
                ui.repeat_at = 0;
            }
        }
    }
    ui.back_seen = back, ui.cancel_seen = cancel;
    ui.last_buttons = buttons;
}

}  // namespace

bool modal() { return ui.screen_open; }

bool touch(uint32_t serial, uint32_t state, int sx, int sy, int x, int y, VkExtent2D e) {
    if (!e.width || !e.height) return false;
    const float scale_y = float(e.height) / kBaseH;
    if (ui.screen_open) {
        // Todo toque es nuestro mientras la pantalla está abierta.
        if (ui.touch_serial != serial) {
            ui.touch_serial = serial;
            ui.drag_from_scroll = ui.scroll;
            ui.touch_dragging = false;
        }
        const int dy = y - sy, dx = x - sx;
        if (std::abs(dy) > 24 || std::abs(dx) > 24) ui.touch_dragging = true;
        if (state == 1) {
            if (ui.touch_dragging)
                ui.scroll = std::clamp(ui.drag_from_scroll - static_cast<int>(dy / scale_y), 0, max_scroll());
        } else if (state == 0 && !ui.touch_dragging) {  // un toque
            const int bar_x = 40 + 1840 - kBackW;
            if (inside(x, y, e, bar_x, kBarY, kBackW, kBarH)) {
                close_screen(true);
            } else if (inside(x, y, e, kListX, kListY, kListW, kListBottom - kListY)) {
                const int list_y = static_cast<int>(y / scale_y) - kListY + ui.scroll;
                const int id = list_y / kRowPitch;
                if (id >= 0 && id < kIds && list_y % kRowPitch < kRowH) {  // la elige y, si no está conseguido, enseña su título
                    // Otra fila: suena el cursor (y su título se enseña en silencio); la misma: suena confirmar.
                    const bool moved = select_row(id);
                    toggle_reveal(id, !moved);
                }
            }
        }
        return true;
    }
    // El botón del menú de pausa: solo si se dibujó en el último frame y en este tamaño de pantalla.
    const bool button_here = ui.button_drawn && ui.button_extent.width == e.width && ui.button_extent.height == e.height;
    if (ui.touch_serial != serial) {
        ui.touch_serial = serial;
        ui.touch_on_button = button_here && inside(sx, sy, e, kButtonX, kButtonY, kButtonW, kButtonH);
    }
    if (!ui.touch_on_button) return false;
    if (state == 0 && button_here && inside(x, y, e, kButtonX, kButtonY, kButtonW, kButtonH) && logros::pause_menu() == 1)
        open_screen();
    if (state != 1) ui.touch_on_button = false;
    return true;
}

void record(VkCommandBuffer cmd, VkImage image, VkExtent2D extent, int bgra, int64_t now, bool panel_open, VkFence done) {
    start_worker();
    gamepad(now);
    ui.button_drawn = false;
    if (bgra != 0) {  // las imágenes van en RGBA; la RP5 (y casi todo Android) presenta en RGBA
        if (!ui.bgra_warned) ui.bgra_warned = true, NVN_LOG("logros: swapchain sin RGBA8: sin logros en el HUD\n");
        close_screen();
        return;
    }
    const int menu = logros::pause_menu();
    // Sin menú de pausa (o sin saber), la pantalla se cierra.
    if (ui.screen_open && menu != 1) close_screen();
    // El aviso siguiente, cuando no hay otro en pantalla.
    if (ui.card_id < 0) {
        const int id = logros::pop_notice();
        if (id >= 0) ui.card_id = id, ui.card_start = 0;
    }
    Output out;
    {
        std::lock_guard lock(g.m);
        Request& r = g.req;
        const bool changed = r.extent_w != int(extent.width) || r.extent_h != int(extent.height) || r.screen != ui.screen_open ||
                             r.scroll != ui.scroll || r.reveal != ui.reveal || r.selected != ui.selected || r.card != ui.card_id;
        r.extent_w = extent.width, r.extent_h = extent.height;
        r.screen = ui.screen_open, r.scroll = ui.scroll, r.reveal = ui.reveal, r.selected = ui.selected, r.card = ui.card_id;
        if (changed) g.wake.notify_one();
        out = g.out;
    }
    // Cada copia, con una barrera delante (detrás del blit, de la captura del reporte y de la copia anterior).
    bool copied = false;
    auto copy = [&](GpuImage& img, int x, int y) {
        transfer_barrier(cmd, image);
        const bool ok = img.copy(cmd, image, extent, x, y, done);
        copied = copied || ok;
        return ok;
    };
    const float sx = float(extent.width) / kBaseW, sy = float(extent.height) / kBaseH;
    // La pantalla, solo cuando la compuesta es la de este tamaño.
    if (ui.screen_open && out.screen && out.screen->w == int(extent.width) && out.screen->h == int(extent.height)) {
        ui.screen.update(out.screen, out.screen_version);
        if (ui.screen.ready() && ui.screen.width() == int(extent.width)) copy(ui.screen, 0, 0);
    }
    // El botón: con el menú de pausa, sin la pantalla ni el panel de ajustes.
    if (menu == 1 && !ui.screen_open && !panel_open && out.button) {
        ui.button.update(out.button, out.button_version);
        if (ui.button.ready() && ui.button.width() == std::max(1, static_cast<int>(std::lround(kButtonW * std::min(sx, sy))))) {
            ui.button_drawn = copy(ui.button, static_cast<int>(std::lround(kButtonX * sx)), static_cast<int>(std::lround(kButtonY * sy)));
            ui.button_extent = extent;
        }
    }
    // El aviso: baja desde arriba, se queda y sube.
    if (ui.card_id >= 0 && out.card && out.card_id == ui.card_id) {
        ui.card.update(out.card, out.card_version);
        if (ui.card.ready() && ui.card.version() == out.card_version) {
            if (!ui.card_start) ui.card_start = now;
            const int64_t t = now - ui.card_start;
            if (t >= kCardNs) {
                ui.card_id = -1;
            } else {
                const float in = std::clamp(float(t) / kCardSlideNs, 0.0f, 1.0f);
                const float out_t = std::clamp(float(kCardNs - t) / kCardSlideNs, 0.0f, 1.0f);
                const float shown = std::min(1 - (1 - in) * (1 - in), 1 - (1 - out_t) * (1 - out_t));
                const int h = ui.card.height(), top = static_cast<int>(std::lround(kCardY * sy));
                const int y = static_cast<int>(std::lround(-h + (top + h) * shown));
                copy(ui.card, (int(extent.width) - ui.card.width()) / 2, y);
            }
        }
    }
    if (copied) transfer_barrier(cmd, image);  // lo que venga detrás (contador, avisos y panel del HUD) va encima
}

}  // namespace nvn::hud_logros
