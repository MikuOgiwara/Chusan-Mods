#include "skin.h"

#include "layout.h"
#include "tile_art.inc"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>

namespace br::skin {

namespace {

constexpr const char* kModName = "betterrandom_mod";

const ModAPI* g_api = nullptr;
std::string g_cache_dir;
std::mutex g_mutex;

struct Produced {
    const char* file;        // game file name
    bool tried = false;
    bool miss_logged = false;
    std::string cache_path;  // empty = not produced
};
Produced g_layout = {layout::kLayoutFile};
Produced g_atlas = {layout::kAtlasFile};
std::atomic<int> g_pattern{-1};
std::atomic<bool> g_layout_ready{false}, g_atlas_ready{false};

void Log(const std::string& text) {
    g_api->log(kModName, text.c_str());
}

// The real file, through the loader (never fopen / CreateFile on a game file
// from a resolver).
bool ReadReal(const char* path, layout::Bytes& out) {
    const std::uint32_t size = g_api->get_real_file_size(path);
    if (!size) return false;
    out.resize(size);
    return g_api->read_real_file(path, out.data(), size) == size;
}

bool WriteCache(const std::string& path, const layout::Bytes& data) {
    std::FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "wb") != 0 || !f) return false;
    const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    std::fclose(f);
    return ok;
}

void Produce(Produced& p, const char* real_path) {
    layout::Bytes real, patched;
    std::string why;
    // the game probes several folders for a file: a path that does not exist
    // is not an answer, the real one comes later
    if (!ReadReal(real_path, real)) {
        if (!p.miss_logged) {
            p.miss_logged = true;
            Log(std::string("tile frame: not readable (waiting for another path): ") + real_path);
        }
        return;
    }
    p.tried = true;
    bool ok = false;
    std::uint32_t pattern = 0;
    if (&p == &g_layout) {
        ok = layout::PatchLayout(real, patched, pattern, why);
    } else {
        ok = layout::PatchAtlas(real, kTileBlocks, sizeof(kTileBlocks), patched, why);
    }
    if (!ok) {
        Log(std::string("tile frame: ") + p.file + " left as is - " + why);
        return;
    }
    const std::string path = g_cache_dir + p.file;
    if (!WriteCache(path, patched)) {
        Log("tile frame: could not write " + path);
        return;
    }
    p.cache_path = path;
    if (&p == &g_layout) {
        g_pattern = static_cast<int>(pattern);
        g_layout_ready = true;
    } else {
        g_atlas_ready = true;
    }
    Log(std::string("tile frame: ") + p.file + " patched");
}

void Resolve(const char* real_path, char* out_path, std::uint32_t out_path_size, void*) {
    Produced* p = layout::EndsWithFile(real_path, g_layout.file)  ? &g_layout
                  : layout::EndsWithFile(real_path, g_atlas.file) ? &g_atlas
                                                                  : nullptr;
    if (!p) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!p->tried) Produce(*p, real_path);
    if (!p->cache_path.empty() && p->cache_path.size() + 1 <= out_path_size) {
        std::memcpy(out_path, p->cache_path.c_str(), p->cache_path.size() + 1);
    }
}

}  // namespace

void Install(const ModAPI* api) {
    g_api = api;
    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string dir(exe);
    const std::size_t slash = dir.find_last_of("\\/");
    dir = slash == std::string::npos ? "" : dir.substr(0, slash + 1);
    g_cache_dir = dir + "mods\\betterrandom_cache\\";
    CreateDirectoryA(g_cache_dir.c_str(), nullptr);
    api->register_asset_resolver(&Resolve, nullptr);
}

int Pattern() {
    return g_layout_ready && g_atlas_ready ? g_pattern.load() : -1;
}

}  // namespace br::skin
