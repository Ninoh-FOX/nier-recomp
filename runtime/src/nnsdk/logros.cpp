// Ver logros.h.
#include "nnsdk/logros.h"
#include "nnsdk/runtime.h"

#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

namespace logros {
namespace {

// <datos>/logros.bin: "NRLG", versión 1, número de logros (47), 47 x int64 (hora unix de cada uno, 0 = no) y el CRC-32
// de todo lo anterior. Little-endian.
constexpr char kMagic[4] = {'N', 'R', 'L', 'G'};
constexpr uint32_t kVersion = 1;
constexpr size_t kFileSize = 4 + 4 + 4 + 8 * kIds + 4;

std::atomic<int64_t> g_times[kIds];
std::atomic<uint64_t> g_changes{0};  // sube con cada logro nuevo (después de publicar su hora)
std::atomic<uint64_t> g_saved{0};    // el valor de g_changes que ya está en el disco
std::atomic<bool> g_started{false}, g_loaded{false};
std::atomic<bool> g_closing{false};  // al cerrar: no se admiten logros nuevos
std::atomic<int> g_inflight{0};      // productores dentro de nnsdk_logro
std::string g_path;

// Avisos para el HUD: anillo de ids (si se llena se pierde un aviso, no el logro, que sigue en g_times).
constexpr uint32_t kNotices = 64;
std::atomic<int32_t> g_notice[kNotices];
std::atomic<uint32_t> g_notice_head{0}, g_notice_tail{0};

std::atomic<int> g_menu{-1}, g_language{-1};
uintptr_t g_main = 0;
constexpr uintptr_t kMenuFlag = 0x139c164, kLanguageA = 0x1287e90, kLanguageB = 0x1916804;

uint32_t crc32(const uint8_t* p, size_t n) {
    uint32_t c = 0xffffffffu;
    for (size_t k = 0; k < n; k++) {
        c ^= p[k];
        for (int b = 0; b < 8; b++) c = c >> 1 ^ (0xedb88320u & (0u - (c & 1)));
    }
    return ~c;
}

// Lo leído de logros.bin. Missing: no existe (se empieza de cero); Unreadable: existe pero no se pudo leer (error de E/S
// o de permisos): no se sabe qué tiene, así que no se puede escribir encima hasta leerlo (se perderían los logros).
enum class Read { Ok, Missing, Damaged, Unreadable };
std::atomic<bool> g_unread{false};  // el fichero existe y aún no se ha podido leer: save() lo reintenta antes de escribir

Read read_file(uint8_t (&buf)[kFileSize + 1], ssize_t* size) {
    *size = -1;
    const int fd = open(g_path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        if (errno == ENOENT) return Read::Missing;
        printf("[logros] no se puede abrir %s: %s\n", g_path.c_str(), strerror(errno));
        return Read::Unreadable;
    }
    // Hasta el final o hasta el byte de más (un fichero más largo de lo debido): read puede devolver menos de lo pedido.
    ssize_t n = 0;
    int err = 0;
    while (n < static_cast<ssize_t>(sizeof buf)) {
        const ssize_t got = read(fd, buf + n, sizeof buf - n);
        if (got < 0 && errno == EINTR) continue;
        if (got < 0) {
            err = errno;
            n = -1;
            break;
        }
        if (got == 0) break;
        n += got;
    }
    close(fd);
    *size = n;
    if (n < 0) {
        printf("[logros] no se puede leer %s: %s\n", g_path.c_str(), strerror(err));
        return Read::Unreadable;
    }
    uint32_t version = 0, count = 0, crc = 0;
    if (n == static_cast<ssize_t>(kFileSize)) {
        memcpy(&version, buf + 4, 4), memcpy(&count, buf + 8, 4), memcpy(&crc, buf + kFileSize - 4, 4);
    }
    if (n != static_cast<ssize_t>(kFileSize) || memcmp(buf, kMagic, 4) != 0 || version != kVersion || count != kIds ||
        crc != crc32(buf, kFileSize - 4))
        return Read::Damaged;
    return Read::Ok;
}

// Junta lo leído con lo que ya hay en memoria (de cada logro, la primera fecha). Devuelve cuántos tiene el fichero.
int merge(const uint8_t* buf) {
    int got = 0;
    for (int k = 0; k < kIds; k++) {
        int64_t t;
        memcpy(&t, buf + 12 + 8 * k, 8);
        if (t <= 0) continue;
        got++;
        int64_t cur = g_times[k].load();
        while ((cur == 0 || t < cur) && !g_times[k].compare_exchange_weak(cur, t)) {
        }
    }
    return got;
}

void load() {
    const char* data = getenv("NIER_DATA");
    g_path = std::string(data ? data : ".") + "/logros.bin";
    uint8_t buf[kFileSize + 1];
    ssize_t n = -1;
    switch (read_file(buf, &n)) {
        case Read::Missing: return;
        case Read::Unreadable: g_unread = true; return;
        case Read::Damaged: {
            // No se pisa: se aparta para poder mirarlo (sin pisar uno apartado antes), y se empieza de cero.
            std::string bad;
            int moved = -1;
            for (int k = 0; k < 100 && moved != 0; k++) {
                bad = g_path + ".mal." + std::to_string(time(nullptr)) + (k ? "." + std::to_string(k) : "");
                // Sin reemplazar nunca otro apartado (RENAME_NOREPLACE); si el sistema de ficheros no lo admite, rename
                // solo si ese nombre no existe.
                moved = static_cast<int>(syscall(SYS_renameat2, AT_FDCWD, g_path.c_str(), AT_FDCWD, bad.c_str(), 1u /* RENAME_NOREPLACE */));
                if (moved != 0 && (errno == ENOSYS || errno == EINVAL)) {
                    if (access(bad.c_str(), F_OK) != 0)
                        moved = rename(g_path.c_str(), bad.c_str());
                    else
                        errno = EEXIST;  // ocupado: el siguiente nombre
                }
                if (moved != 0 && errno != EEXIST) break;  // otro error: no se sigue probando nombres
            }
            if (moved == 0) {
                printf("[logros] %s dañado (%zd bytes): apartado como %s\n", g_path.c_str(), n, bad.c_str());
            } else {
                printf("[logros] %s dañado (%zd bytes) y no se pudo apartar (%s): no se escribirá encima\n", g_path.c_str(), n,
                       strerror(errno));
                g_unread = true;
            }
            return;
        }
        case Read::Ok: break;
    }
    printf("[logros] %d de %d conseguidos (de %s)\n", merge(buf), kIds, g_path.c_str());
}

// Escribe el estado actual: temporal en la misma carpeta, fsync, rename y fsync de la carpeta. false si algo falla
// (el fichero anterior queda intacto).
bool save() {
    if (g_unread) {  // primero, leer lo que ya tiene el fichero; sin eso no se escribe encima
        uint8_t old[kFileSize + 1];
        ssize_t n = -1;
        const Read r = read_file(old, &n);
        if (r == Read::Unreadable || r == Read::Damaged) return false;
        if (r == Read::Ok) printf("[logros] %s leído al fin: %d logros juntados\n", g_path.c_str(), merge(old));
        g_unread = false;
    }
    uint8_t buf[kFileSize];
    memcpy(buf, kMagic, 4);
    const uint32_t version = kVersion, count = kIds;
    memcpy(buf + 4, &version, 4), memcpy(buf + 8, &count, 4);
    for (int k = 0; k < kIds; k++) {
        const int64_t t = g_times[k].load();
        memcpy(buf + 12 + 8 * k, &t, 8);
    }
    const uint32_t crc = crc32(buf, kFileSize - 4);
    memcpy(buf + kFileSize - 4, &crc, 4);
    const std::string tmp = g_path + ".tmp";
    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return printf("[logros] no se puede crear %s: %s\n", tmp.c_str(), strerror(errno)), false;
    bool ok = write(fd, buf, kFileSize) == static_cast<ssize_t>(kFileSize) && fsync(fd) == 0;
    const int err = errno;
    close(fd);
    if (!ok || rename(tmp.c_str(), g_path.c_str()) != 0) {
        printf("[logros] no se pudo guardar %s: %s\n", g_path.c_str(), strerror(ok ? errno : err));
        unlink(tmp.c_str());
        return false;
    }
    // El rename solo cuenta cuando su carpeta está en el disco.
    const std::string dir = g_path.substr(0, g_path.find_last_of('/'));
    const int d = open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (d < 0) return printf("[logros] no se puede abrir %s: %s\n", dir.c_str(), strerror(errno)), false;
    const bool synced = fsync(d) == 0;
    const int derr = errno;
    close(d);
    if (!synced) return printf("[logros] fsync de %s: %s\n", dir.c_str(), strerror(derr)), false;
    return true;
}

// Hilo que guarda: mira cada 100 ms si hay logros nuevos sin guardar.
void* writer(void*) {
    for (;;) {
        const uint64_t changes = g_changes.load(std::memory_order_acquire);
        if (changes != g_saved.load()) {
            if (save()) {
                g_saved.store(changes, std::memory_order_release);
                printf("[logros] guardado (%d de %d)\n", unlocked_count(), kIds);
                fflush(stdout);
            } else {
                usleep(900'000);  // reintenta más tarde; el anterior sigue valiendo
            }
        }
        usleep(100'000);
    }
    return nullptr;
}

// Lectura de un u32 del proceso sin riesgo de SIGSEGV.
bool read_u32(uintptr_t addr, uint32_t* out) {
    iovec local{out, 4}, remote{reinterpret_cast<void*>(addr), 4};
    return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == 4;
}

// El valor del juego -> el orden del port (el del menú: 0 japonés … 10 coreano). El juego numera sus idiomas como su
// tabla de sufijos de ficheros (main+0x12768d8, índice valor - 1): 0 japonés (sin sufijo), 1 _us, 2 _gb, 3 _de, 4 _fr,
// 5 _es, 6 _it, 7 _pt, 8 _fc, 9 _el, 10 _ru, 11 _nl, 12 _cn, 13 _tw, 14 _kr. Las variantes sin textos propios en la
// RomFS de Switch: _fc con francés; _gb, _pt y _el con inglés. -1 si no es ninguno.
int from_game_language(uint32_t value) {
    static const int8_t kMap[] = {0, 1, 1, 4, 2, 5, 3, 1, 2, 1, 6, 7, 8, 9, 10};
    return value < sizeof kMap ? kMap[value] : -1;
}

// Hilo que mira el menú de pausa y el idioma cada 100 ms.
void* watcher(void*) {
    int last_language = -1;
    for (;;) {
        uint32_t menu = 0, a = 0, b = 0;
        g_menu.store(read_u32(g_main + kMenuFlag, &menu) ? (menu == 1 ? 1 : 0) : -1, std::memory_order_release);
        // El idioma solo cuenta si las dos copias coinciden dos lecturas seguidas.
        const int now = read_u32(g_main + kLanguageA, &a) && read_u32(g_main + kLanguageB, &b) && a == b
                            ? from_game_language(a)
                            : -1;
        if (now >= 0 && now == last_language && g_language.load() != now) {
            g_language.store(now, std::memory_order_release);
            printf("[logros] idioma de los textos: %d\n", now);
        }
        last_language = now;
        usleep(100'000);
    }
    return nullptr;
}

void spawn(void* (*fn)(void*), const char* name) {
    pthread_t t;
    if (pthread_create(&t, nullptr, fn, nullptr) == 0) {
        pthread_setname_np(t, name);
        pthread_detach(t);
    } else {
        printf("[logros] sin hilo %s\n", name);
    }
}

}  // namespace

int64_t unlocked_at(int id) { return id >= 0 && id < kIds ? g_times[id].load(std::memory_order_acquire) : 0; }

int unlocked_count() {
    int n = 0;
    for (const auto& t : g_times) n += t.load(std::memory_order_relaxed) > 0;
    return n;
}

int pop_notice() {
    const uint32_t tail = g_notice_tail.load(std::memory_order_relaxed);
    if (tail == g_notice_head.load(std::memory_order_acquire)) return -1;
    // El productor reserva el hueco (head) antes de escribirlo: hasta que lo escribe vale -1 y se espera al frame siguiente.
    const int id = g_notice[tail % kNotices].exchange(-1, std::memory_order_acq_rel);
    if (id < 0) return -1;
    g_notice_tail.store(tail + 1, std::memory_order_release);
    return id;
}

int pause_menu() { return g_menu.load(std::memory_order_acquire); }

namespace {
// El sonido pedido y la generación de la ventana (NnsdkInput::hud_cancel) en que se pidió: si la app pasa a segundo
// plano o cambia de ventana antes de que el juego lo tome, ya no suena.
std::atomic<uint64_t> g_sound{kSoundNone};
uint32_t window_generation() {
    const NnsdkInput* in = nnsdk::host().input;
    return in ? in->hud_cancel.load(std::memory_order_acquire) : 0;
}
}  // namespace
void request_sound(Sound s, uint32_t generation) {
    NnsdkInput* in = nnsdk::host().input;
    if (!in) return;
    std::lock_guard lock(in->hud_mutex);  // el loader cambia hud_allowed/hud_cancel y vacía el buzón con este candado
    if (s == kSoundNone) return g_sound.store(0, std::memory_order_release);
    if (!in->hud_allowed || in->hud_cancel.load(std::memory_order_acquire) != generation) return;
    g_sound.store(uint64_t{generation} << 32 | s, std::memory_order_release);
}
int language() { return g_language.load(std::memory_order_acquire); }

void start(uintptr_t main_base) {
    if (g_started.exchange(true)) return;
    for (auto& n : g_notice) n.store(-1);
    load();
    g_loaded = true;
    spawn(writer, "logros-disco");
    g_main = main_base;
    if (main_base) spawn(watcher, "logros-juego");
}

}  // namespace logros

using namespace logros;

extern "C" __attribute__((visibility("default"))) void nnsdk_logro(uint32_t user, uint32_t id) {
    if (id >= static_cast<uint32_t>(kIds) || user > 3 || !g_loaded.load(std::memory_order_acquire)) return;
    // Admisión: el cierre (nnsdk_logros_flush) primero la cierra y luego espera a los que ya entraron.
    g_inflight.fetch_add(1, std::memory_order_seq_cst);
    if (g_closing.load(std::memory_order_seq_cst)) {
        g_inflight.fetch_sub(1, std::memory_order_release);
        return;
    }
    int64_t expected = 0;
    const time_t clock = time(nullptr);
    const int64_t now = clock > 0 ? static_cast<int64_t>(clock) : 1;
    if (!g_times[id].compare_exchange_strong(expected, now, std::memory_order_acq_rel)) {  // ya lo tenía
        g_inflight.fetch_sub(1, std::memory_order_release);
        return;
    }
    g_changes.fetch_add(1, std::memory_order_release);
    g_inflight.fetch_sub(1, std::memory_order_release);
    // Un solo productor a la vez en la práctica (el juego), pero el anillo admite varios: se reserva el hueco con CAS.
    for (;;) {
        uint32_t head = g_notice_head.load(std::memory_order_relaxed);
        if (head - g_notice_tail.load(std::memory_order_acquire) >= kNotices) break;  // lleno: sin aviso
        if (g_notice_head.compare_exchange_weak(head, head + 1, std::memory_order_acq_rel)) {
            g_notice[head % kNotices].store(static_cast<int32_t>(id), std::memory_order_release);
            break;
        }
    }
}

extern "C" __attribute__((visibility("default"))) bool nnsdk_logros_flush(int timeout_ms) {
    if (!g_started.load()) return true;
    g_closing.store(true, std::memory_order_seq_cst);
    int waited = 0;
    for (; g_inflight.load(std::memory_order_seq_cst) != 0 && waited < timeout_ms; waited += 5) usleep(5'000);
    const uint64_t want = g_changes.load(std::memory_order_acquire);
    for (; g_saved.load(std::memory_order_acquire) < want; waited += 10) {
        if (waited >= timeout_ms) {
            printf("[logros] CIERRE CON LOGROS SIN GUARDAR: %llu cambios pendientes (%d productores dentro)\n",
                   static_cast<unsigned long long>(want - g_saved.load()), g_inflight.load());
            fflush(stdout);
            return false;
        }
        usleep(10'000);
    }
    printf("[logros] cierre: todo guardado\n");
    fflush(stdout);
    return true;
}

extern "C" __attribute__((visibility("default"))) int nnsdk_logros_sonido() {
    if (g_sound.load(std::memory_order_relaxed) == 0) return kSoundNone;  // lo normal: sin escribir
    const uint64_t v = g_sound.exchange(0, std::memory_order_acq_rel);
    const NnsdkInput* in = nnsdk::host().input;
    // Lo más cerca posible de la reproducción y sin el candado: pedido antes de irse a segundo plano, o ya en él.
    if (!in || !in->hud_allowed || static_cast<uint32_t>(v >> 32) != window_generation()) return kSoundNone;
    return static_cast<int>(v & 0xffffffffu);
}
