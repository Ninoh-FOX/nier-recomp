#include <atomic>
#include <time.h>
// nn::fs sobre carpetas de la Flip. Cada punto de montaje del juego ("rom:", "save:"…) se
// traduce a una carpeta bajo NIER_DATA (por defecto /sdcard/NieR):
//   rom:  -> romfs/      (RomFS del juego con el update aplicado)
//   aoc:  -> aoc/<n>/    (DLC; el único del juego lo da el port: ver dlc_dir)
//   save: -> save/       (partidas)
// salvo que <datos>/rutas.txt diga otra cosa para rom: y aoc: (rutas.h).

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "nnsdk/rutas.h"
#include "nnsdk/runtime.h"
#include "nnsdk/host.h"
#include "nnsdk/types.h"
#include "dlc_cpk.h"  // generado por tools/dlc_cpk.py

namespace nn {
namespace account {
struct Uid {
    uint64_t data[2];
};
}  // namespace account

namespace fs {

struct FileHandle {
    void* handle;
};
struct DirectoryHandle {
    void* handle;
};
struct DirectoryEntry {
    char name[769];
    char reserved0[3];
    int8_t type;
    char reserved1[3];
    int64_t size;
};
struct WriteOption {
    int flags;
};
enum DirectoryEntryType { DirectoryEntryType_Directory = 0, DirectoryEntryType_File = 1 };

}  // namespace fs
}  // namespace nn

using namespace nn;
using namespace nn::fs;

namespace {

// Códigos de nn::fs (módulo 2): PathNotFound, PathAlreadyExists, TargetNotFound.
constexpr Result kPathNotFound{0x202}, kPathAlreadyExists{0x402}, kTargetNotFound{0x7D402};
constexpr int kOpenWrite = 2, kOpenAppend = 4;
constexpr int kDirOpenDirs = 1, kDirOpenFiles = 2;

std::mutex g_mounts_m;
std::map<std::string, std::string> g_mounts;
std::atomic<int> g_logged_opens{0};  // varios hilos abren a la vez

struct File {
    int fd;
    int mode;
    bool save;
};
struct Directory {
    std::vector<DirectoryEntry> entries;
    size_t next = 0;
};

// Transacciones de la partida. Cada cambio (y el Commit) se hace entero con g_save_m tomado, así que quien lo tiene sabe
// que no hay ninguno a medias; g_save_dirty: hay cambios sin Commit; g_save_closed: la app se cierra y no se admite ninguno
// más. Cuenta lo que se resuelve por el montaje de la partida (<datos>/save).
std::mutex g_save_m;
bool g_save_dirty = false;
void save_dirty_locked(bool on) {
    g_save_dirty = on;
    if (NnsdkWindow* w = nnsdk::host().window_state) w->save_pending = on;
}
bool g_save_closed = false;

// Sin esperar nunca (la llama el hilo que atiende a Android): con algo en curso o sin Commit, no.
bool try_close() {
    std::unique_lock lock(g_save_m, std::try_to_lock);
    if (!lock || g_save_dirty) return false;
    g_save_closed = true;
    return true;
}

std::string data_dir() {
    const char* env = getenv("NIER_DATA");
    return env ? env : "/sdcard/NieR";
}

// pwrite entera: reintenta si la corta una señal o escribe menos; si no avanza, errno queda puesto (ENOSPC si no lo dijo).
bool write_all(int fd, const void* buffer, size_t size, int64_t offset) {
    const auto* p = static_cast<const uint8_t*>(buffer);
    while (size) {
        const ssize_t n = pwrite(fd, p, size, offset);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            if (n == 0) errno = ENOSPC;
            return false;
        }
        p += n, size -= static_cast<size_t>(n), offset += n;
    }
    return true;
}

Result from_errno() {
    if (errno == ENOENT || errno == ENOTDIR) return kPathNotFound;
    if (errno == EEXIST) return kPathAlreadyExists;
    return kTargetNotFound;
}

void mount(const char* name, const std::string& dir) {
    mkdir(dir.c_str(), 0775);
    std::lock_guard lock(g_mounts_m);
    g_mounts[name] = dir;
    printf("[fs] %s: -> %s\n", name, dir.c_str());
}

// "rom:/data/a.dat" -> "<carpeta de rom>/data/a.dat". Vacío si el punto de montaje no existe.
// Los componentes vacíos y "." sobran, y ".." no se admite: la ruta no sale del montaje, que es quien dice si es partida.
std::string host_path(const char* path, bool* save = nullptr) {
    const char* colon = strchr(path, ':');
    if (!colon) return {};
    std::string out;
    {
        std::lock_guard lock(g_mounts_m);
        auto it = g_mounts.find(std::string(path, colon - path));
        if (it == g_mounts.end()) return {};
        out = it->second;
    }
    if (save) *save = out == data_dir() + "/save";
    for (const char* p = colon + 1; *p;) {
        const char* e = strchr(p, '/');
        const std::string part(p, e ? static_cast<size_t>(e - p) : strlen(p));
        p += part.size() + (e ? 1 : 0);
        if (part.empty() || part == ".") continue;
        if (part == "..") return {};
        out += "/" + part;
    }
    return out;
}

// Un cambio en la partida: candado mientras dura, y queda pendiente de Commit aunque falle (pudo quedarse a medias).
template <typename Fn>
Result change(bool save, Fn fn) {
    bool touched = true;
    if (!save) return fn(touched);
    std::lock_guard lock(g_save_m);
    if (g_save_closed) return kTargetNotFound;
    const bool before = g_save_dirty;
    save_dirty_locked(true);
    const Result r = fn(touched);
    if (!touched) save_dirty_locked(before);
    return r;
}

// El único DLC del juego (0100B8E016F77001, índice 1) no trae datos: su RomFS es data500.cpk, un CPK con
// dlc/custom_01.txt = "1", que es lo que el juego mira para darlo por instalado. El port lo da siempre (salvo
// <datos>/sin_dlc): nn::aoc lo cuenta y MountAddOnContent monta su contenido. Por orden: la carpeta de rutas.txt
// ("aoc 1="), la de siempre (<datos>/aoc/1) si alguien puso ahí su DLC, o la del port (<datos>/aoc_port/1), donde se
// escribe el CPK generado por tools/dlc_cpk.py si falta o no es idéntico. Se prepara una vez, antes de anunciarlo: el
// juego aborta si el montaje de un DLC anunciado falla.
constexpr int kDlcIndex = 1;
constexpr char kDlcFile[] = "/data500.cpk";  // el juego abre "aoc:/data500.cpk"

bool readable(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(path.c_str(), R_OK) == 0;
}

bool same_as_generated(const std::string& path) {
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    uint8_t buf[sizeof kDlcCpk + 1];
    size_t got = 0;
    for (ssize_t n; got < sizeof buf && (n = read(fd, buf + got, sizeof buf - got)) > 0;) got += static_cast<size_t>(n);
    close(fd);
    return got == sizeof kDlcCpk && memcmp(buf, kDlcCpk, sizeof kDlcCpk) == 0;
}

// Escribe el CPK en dir (carpeta del port): tmp, fsync y rename. true si queda idéntico.
bool write_generated(const std::string& dir) {
    const std::string path = dir + kDlcFile;
    if (same_as_generated(path)) return true;
    mkdir((data_dir() + "/aoc_port").c_str(), 0775);
    mkdir(dir.c_str(), 0775);
    const std::string tmp = path + ".tmp";
    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0664);
    bool ok = fd >= 0 && write(fd, kDlcCpk, sizeof kDlcCpk) == static_cast<ssize_t>(sizeof kDlcCpk);
    if (fd >= 0) ok = fsync(fd) == 0 && ok, ok = close(fd) == 0 && ok;
    ok = ok && rename(tmp.c_str(), path.c_str()) == 0;
    if (!ok) {
        printf("[fs] DLC: no se pudo escribir %s (errno %d)\n", path.c_str(), errno);
        unlink(tmp.c_str());
        return false;
    }
    printf("[fs] DLC: escrito %s\n", path.c_str());
    return same_as_generated(path);
}

// La carpeta que se monta para el DLC; vacía si está apagado o no hay ninguna utilizable.
const std::string& dlc_dir() {
    static const std::string dir = []() -> std::string {
        if (access((data_dir() + "/sin_dlc").c_str(), F_OK) == 0) {
            printf("[fs] DLC: apagado (sin_dlc)\n");
            return {};
        }
        const auto& aoc = rutas::get().aoc;
        if (const auto it = aoc.find(kDlcIndex); it != aoc.end()) {
            if (readable(it->second + kDlcFile)) return it->second;
            printf("[fs] DLC: rutas.txt apunta a %s, sin %s legible\n", it->second.c_str(), kDlcFile);
            return {};
        }
        if (const std::string own = data_dir() + "/aoc/" + std::to_string(kDlcIndex); readable(own + kDlcFile)) return own;
        const std::string port = data_dir() + "/aoc_port/" + std::to_string(kDlcIndex);
        return write_generated(port) ? port : std::string();
    }();
    return dir;
}

void log_open(const char* path, bool ok) {
    if (!ok)
        printf("[fs] no existe: %s\n", path);
    else if (g_logged_opens++ < 40)
        printf("[fs] abre %s\n", path);
}

}  // namespace

namespace nn::fs {

void SetAllocator(void* (*)(size_t), void (*)(void*, size_t)) {}

Result QueryMountRomCacheSize(size_t* out) {
    *out = 0;
    return ResultSuccess;
}
Result QueryMountAddOnContentCacheSize(size_t* out, int) {
    *out = 0;
    return ResultSuccess;
}

Result MountRom(const char* name, void*, size_t) {
    mount(name, rutas::get().romfs);
    return ResultSuccess;
}
Result MountAddOnContent(const char* name, int index, void*, size_t) {
    if (index == kDlcIndex) {  // el del juego: solo la carpeta ya preparada (la que se anunció)
        if (dlc_dir().empty()) return kTargetNotFound;
        mount(name, dlc_dir());
        return ResultSuccess;
    }
    const auto& aoc = rutas::get().aoc;
    if (const auto it = aoc.find(index); it != aoc.end()) {
        mount(name, it->second);
    } else {
        mkdir((data_dir() + "/aoc").c_str(), 0775);
        mount(name, data_dir() + "/aoc/" + std::to_string(index));
    }
    return ResultSuccess;
}
Result EnsureSaveData(const account::Uid&) {
    mkdir(data_dir().c_str(), 0775);
    mkdir((data_dir() + "/save").c_str(), 0775);
    return ResultSuccess;
}
Result MountSaveData(const char* name, const account::Uid& uid) {
    EnsureSaveData(uid);
    mount(name, data_dir() + "/save");
    return ResultSuccess;
}
Result Commit(const char* name) {
    printf("[fs] commit %s\n", name);
    bool save = false;
    {
        std::lock_guard lock(g_mounts_m);
        const auto it = g_mounts.find(name);
        save = it != g_mounts.end() && it->second == data_dir() + "/save";
    }
    if (!save) {
        sync();
        return ResultSuccess;
    }
    std::lock_guard lock(g_save_m);
    if (g_save_closed) return kTargetNotFound;
    sync();
    save_dirty_locked(false);
    return ResultSuccess;
}
void Unmount(const char* name) {
    std::lock_guard lock(g_mounts_m);
    g_mounts.erase(name);
}

Result OpenFile(FileHandle* out, const char* path, int mode) {
    bool save = false;
    std::string p = host_path(path, &save);
    int flags = (mode & kOpenWrite) ? O_RDWR : O_RDONLY;
    int fd = p.empty() ? -1 : open(p.c_str(), flags | O_CLOEXEC);
    const int err = errno;  // antes de registrarlo: printf puede cambiarlo
    log_open(path, fd >= 0);
    if (fd < 0) {
        errno = err;
        return p.empty() ? kPathNotFound : from_errno();
    }
    out->handle = new File{fd, mode, save};
    return ResultSuccess;
}
void CloseFile(FileHandle h) {
    auto* f = static_cast<File*>(h.handle);
    close(f->fd);
    delete f;
}
// Como en la Switch: se lee todo lo pedido salvo que antes se acabe el fichero. Un pread puede devolver menos de lo pedido
// (en /sdcard, que va por FUSE) o fallar con EINTR; el juego no mira cuánto se leyó. Un error a mitad es un error (con lo
// leído en *out), no un éxito con el resto del búfer sin rellenar.
Result ReadFile(size_t* out, FileHandle h, int64_t offset, void* buffer, size_t size) {
    const int fd = static_cast<File*>(h.handle)->fd;
    if (offset < 0 || size > static_cast<uint64_t>(INT64_MAX - offset)) {  // fuera de rango
        if (out) *out = 0;
        return kTargetNotFound;
    }
    size_t got = 0;
    int extra = 0;  // lecturas de más (cortas o interrumpidas)
    while (got < size) {
        const ssize_t n = pread(fd, static_cast<uint8_t*>(buffer) + got, size - got, offset + static_cast<int64_t>(got));
        if (n < 0 && errno == EINTR) {
            extra++;
            continue;
        }
        if (n < 0) {
            const int err = errno;
            if (out) *out = got;
            errno = err;
            return from_errno();
        }
        if (n == 0) break;  // fin del fichero
        got += static_cast<size_t>(n);
        if (got < size) extra++;
    }
    static std::atomic<int> logged{0};
    if (extra && logged.fetch_add(1) < 30)
        printf("[fs] lectura completada en %d pasos más: %zu de %zu bytes desde %lld\n", extra, got, size,
               static_cast<long long>(offset));
    if (out) *out = got;
    return ResultSuccess;
}
Result ReadFile(FileHandle h, int64_t offset, void* buffer, size_t size) {
    return ReadFile(nullptr, h, offset, buffer, size);
}
Result WriteFile(FileHandle h, int64_t offset, const void* buffer, size_t size, const WriteOption&) {
    auto* f = static_cast<File*>(h.handle);
    if (!(f->mode & (kOpenWrite | kOpenAppend))) return kTargetNotFound;
    if (!f->save) return write_all(f->fd, buffer, size, offset) ? ResultSuccess : from_errno();
    std::lock_guard lock(g_save_m);
    if (g_save_closed) return kTargetNotFound;
    save_dirty_locked(true);  // antes: una escritura corta también deja la partida a medias (y la marca se queda)
    return write_all(f->fd, buffer, size, offset) ? ResultSuccess : from_errno();
}
// Un fsync fallido es un error de E/S y se dice; EINVAL/ENOSYS (el sistema de ficheros no sabe sincronizar) no.
Result FlushFile(FileHandle h) {
    if (fsync(static_cast<File*>(h.handle)->fd) == 0 || errno == EINVAL || errno == ENOSYS) return ResultSuccess;
    printf("[fs] fsync: %s\n", strerror(errno));
    return kTargetNotFound;
}
Result GetFileSize(int64_t* out, FileHandle h) {
    struct stat st;
    if (fstat(static_cast<File*>(h.handle)->fd, &st) != 0) return from_errno();
    *out = st.st_size;
    return ResultSuccess;
}
Result SetFileSize(FileHandle h, int64_t size) {
    auto* f = static_cast<File*>(h.handle);
    return change(f->save, [&](bool&) -> Result { return ftruncate(f->fd, size) == 0 ? ResultSuccess : from_errno(); });
}

Result CreateFile(const char* path, int64_t size) {
    bool save = false;
    std::string p = host_path(path, &save);
    printf("[fs] crea %s (%lld bytes)\n", path, static_cast<long long>(size));
    return change(save, [&](bool& touched) -> Result {
        int fd = p.empty() ? -1 : open(p.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0664);
        touched = fd >= 0;
        if (fd < 0) return p.empty() ? kPathNotFound : from_errno();
        const bool ok = ftruncate(fd, size) == 0;
        const Result r = ok ? ResultSuccess : from_errno();
        close(fd);
        return r;
    });
}
Result DeleteFile(const char* path) {
    bool save = false;
    std::string p = host_path(path, &save);
    return change(save, [&](bool& touched) -> Result {
        touched = !p.empty() && unlink(p.c_str()) == 0;
        return touched ? ResultSuccess : p.empty() ? kPathNotFound : from_errno();
    });
}
Result RenameFile(const char* from, const char* to) {
    bool sa = false, sb = false;
    std::string a = host_path(from, &sa), b = host_path(to, &sb);
    return change(sa || sb, [&](bool& touched) -> Result {
        touched = !a.empty() && !b.empty() && rename(a.c_str(), b.c_str()) == 0;
        return touched ? ResultSuccess : a.empty() || b.empty() ? kPathNotFound : from_errno();
    });
}
Result GetEntryType(DirectoryEntryType* out, const char* path) {
    std::string p = host_path(path);
    struct stat st;
    if (p.empty() || stat(p.c_str(), &st) != 0) return kPathNotFound;
    *out = S_ISDIR(st.st_mode) ? DirectoryEntryType_Directory : DirectoryEntryType_File;
    return ResultSuccess;
}

Result OpenDirectory(DirectoryHandle* out, const char* path, int mode) {
    std::string p = host_path(path);
    DIR* d = p.empty() ? nullptr : opendir(p.c_str());
    if (!d) {
        printf("[fs] no existe la carpeta: %s\n", path);
        return kPathNotFound;
    }
    auto* dir = new Directory;
    while (dirent* e = readdir(d)) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        struct stat st;
        if (stat((p + "/" + e->d_name).c_str(), &st) != 0) continue;
        bool is_dir = S_ISDIR(st.st_mode);
        if (!(mode & (is_dir ? kDirOpenDirs : kDirOpenFiles))) continue;
        DirectoryEntry entry{};
        snprintf(entry.name, sizeof entry.name, "%s", e->d_name);
        entry.type = is_dir ? DirectoryEntryType_Directory : DirectoryEntryType_File;
        entry.size = is_dir ? 0 : st.st_size;
        dir->entries.push_back(entry);
    }
    closedir(d);
    out->handle = dir;
    return ResultSuccess;
}
void CloseDirectory(DirectoryHandle h) { delete static_cast<Directory*>(h.handle); }
Result GetDirectoryEntryCount(int64_t* out, DirectoryHandle h) {
    *out = static_cast<Directory*>(h.handle)->entries.size();
    return ResultSuccess;
}
Result ReadDirectory(int64_t* out, DirectoryEntry* entries, DirectoryHandle h, int64_t max) {
    auto* dir = static_cast<Directory*>(h.handle);
    int64_t n = 0;
    while (n < max && dir->next < dir->entries.size()) entries[n++] = dir->entries[dir->next++];
    *out = n;
    return ResultSuccess;
}

}  // namespace nn::fs

// nn::aoc: el juego cuenta sus DLC al arrancar (y al cargar), los lista y monta cada uno como "aoc:".
namespace nn::aoc {
int CountAddOnContent() { return dlc_dir().empty() ? 0 : 1; }
int ListAddOnContent(int* out, int offset, int count) {
    if (!out || offset != 0 || count < 1 || dlc_dir().empty()) return 0;
    out[0] = kDlcIndex;
    return 1;
}
}  // namespace nn::aoc

// fopen del juego. En la Switch la libc entiende los montajes de nn::fs ("rom:/…"); la de bionic no, y devolvía NULL: así se
// precarga la iluminación global (rom:/Enlighten/*.enlMeta y *.rss) y sin ella los interiores se iluminaban con el cubo de
// cielo. Solo lectura: lo que escribe pasa por nn::fs (el candado de la partida). fread, fseek… son las de bionic, como el
// FILE que se devuelve. imports.cpp enlaza aquí "fopen": con ese nombre, también pasarían por ella las llamadas propias.
extern "C" __attribute__((visibility("default"))) FILE* nnsdk_fopen(const char* path, const char* mode) {
    if (!path || !mode) {
        errno = EINVAL;
        return nullptr;
    }
    const std::string p = host_path(path);
    if (p.empty() && !strncmp(path, "rom:", 4)) {  // montaje ausente o ruta que se sale de él
        errno = ENOENT;
        return nullptr;
    }
    if (p.empty()) return fopen(path, mode);  // no es de un montaje
    if (strcmp(mode, "r") && strcmp(mode, "rb")) {
        errno = EROFS;
        return nullptr;
    }
    FILE* f = fopen(p.c_str(), "rbe");
    if (!f) {
        const int error = errno;
        static std::atomic<int> failed{0};
        if (failed++ < 20) printf("[fs] fopen %s: errno %d\n", path, error);
        errno = error;
    }
    return f;
}

// Desde nnsdk_attach, antes de arrancar el juego.
namespace nnsdk {
void publish_save_gate() {
    if (NnsdkWindow* w = host().window_state) w->try_close = &try_close;
}
}  // namespace nnsdk
