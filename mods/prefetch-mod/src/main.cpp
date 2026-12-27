// Cold-boot speed-up: reads the files the game opens at boot ahead of it, in
// parallel, so the game's serial opens hit the Windows file cache.
// The list (prefetch.lst, next to the DLL) is recorded from the game's own
// opens and completed at every boot; delete it to start over.
#include <chusan/modapi.h>

#include <windows.h>
#include <winternl.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

constexpr const char* kName = "prefetch_mod";
constexpr const char* kListName = "prefetch.lst";
constexpr LONGLONG kMaxSize = 4 << 20;  // bigger files are not read-ahead

HMODULE g_self;
std::string g_list_path;
CRITICAL_SECTION g_lock;
std::unordered_set<std::string> g_seen;
std::string g_new;                 // new paths waiting to be appended to the list
std::vector<std::string> g_files;  // list read at start
std::atomic<size_t> g_next{0};
bool g_dds = true;
bool g_low_io = true;
thread_local bool t_prefetching = false;

bool Skip(const char* p) {
    if (p[0] == '\\' && p[1] == '\\') return true;  // pipes, devices, UNC: opening them can block
    const char* dot = std::strrchr(p, '.');
    if (!dot) return false;
    static const char* const bad[] = {".awb", ".afb", ".acb", ".mp4", ".usm", ".wav", ".ogg"};
    for (const char* b : bad)
        if (_stricmp(dot, b) == 0) return true;
    return false;
}

// Never opens files (recursion): only records new paths.
void Resolver(const char* path, char*, std::uint32_t, void*) {
    if (t_prefetching || Skip(path)) return;
    EnterCriticalSection(&g_lock);
    if (g_seen.insert(path).second) {
        g_new += path;
        g_new += '\n';
    }
    LeaveCriticalSection(&g_lock);
}

DWORD WINAPI Recorder(void*) {
    t_prefetching = true;  // its own opens must not be recorded
    for (;;) {
        Sleep(2000);
        std::string out;
        EnterCriticalSection(&g_lock);
        out.swap(g_new);
        LeaveCriticalSection(&g_lock);
        if (out.empty()) continue;
        HANDLE h = CreateFileA(g_list_path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                               OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        DWORD n;
        WriteFile(h, out.data(), DWORD(out.size()), &n, nullptr);
        CloseHandle(h);
    }
}

using NtCreateFileFn = LONG(NTAPI*)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PIO_STATUS_BLOCK,
                                    PLARGE_INTEGER, ULONG, ULONG, ULONG, ULONG, PVOID, ULONG);
using NtReadFileFn = LONG(NTAPI*)(HANDLE, HANDLE, PVOID, PVOID, PIO_STATUS_BLOCK, PVOID, ULONG,
                                  PLARGE_INTEGER, PULONG);
using NtQueryInfoFn = LONG(NTAPI*)(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, int);
using NtCloseFn = LONG(NTAPI*)(HANDLE);
using NtSetThreadInfoFn = LONG(NTAPI*)(HANDLE, int, PVOID, ULONG);
NtSetThreadInfoFn pNtSetThreadInfo;
NtCreateFileFn pNtCreateFile;
NtReadFileFn pNtReadFile;
NtQueryInfoFn pNtQueryInfo;
NtCloseFn pNtClose;

void ReadAhead(const std::string& path, char* buf, ULONG buf_size) {
    wchar_t full[MAX_PATH];
    wchar_t nt[MAX_PATH + 8] = L"\\??\\";
    wchar_t wide[MAX_PATH];
    if (!MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, wide, MAX_PATH)) return;
    DWORD n = GetFullPathNameW(wide, MAX_PATH, full, nullptr);  // pure string work, opens nothing
    if (!n || n >= MAX_PATH || full[0] == L'\\') return;
    wcscat_s(nt, full);
    UNICODE_STRING us;
    us.Buffer = nt;
    us.Length = USHORT(wcslen(nt) * 2);
    us.MaximumLength = us.Length + 2;
    OBJECT_ATTRIBUTES oa{sizeof(oa), nullptr, &us, 0x40 /*OBJ_CASE_INSENSITIVE*/, nullptr, nullptr};
    IO_STATUS_BLOCK io{};
    HANDLE h;
    // FILE_READ_DATA | SYNCHRONIZE; share all; FILE_OPEN; non-directory, synchronous, sequential
    if (pNtCreateFile(&h, 0x1 | 0x100000, &oa, &io, nullptr, 0, 7, 1, 0x40 | 0x20 | 0x4, nullptr, 0) < 0) return;
    struct { LONGLONG alloc, eof; ULONG links; BOOLEAN del, dir; } info{};
    if (pNtQueryInfo(h, &io, &info, sizeof(info), 5 /*FileStandardInformation*/) >= 0 && !info.dir &&
        info.eof <= kMaxSize) {
        while (pNtReadFile(h, nullptr, nullptr, nullptr, &io, buf, buf_size, nullptr, nullptr) >= 0 &&
               io.Information) {}
    }
    pNtClose(h);
}

DWORD WINAPI Worker(void*) {
    t_prefetching = true;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    if (g_low_io && pNtSetThreadInfo) {
        ULONG low = 1;  // IoPriorityLow: the game's own reads go first
        pNtSetThreadInfo(GetCurrentThread(), 22 /*ThreadIoPriority*/, &low, sizeof(low));
    }
    std::vector<char> buf(64 << 10);
    for (size_t i; (i = g_next++) < g_files.size();) {
        const std::string& f = g_files[i];
        if (!g_dds && f.size() > 4 && _stricmp(f.c_str() + f.size() - 4, ".dds") == 0) continue;
        ReadAhead(f, buf.data(), DWORD(buf.size()));
    }
    return 0;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE h, DWORD, void*) {
    g_self = h;
    return TRUE;
}

extern "C" __declspec(dllexport) void ModOnLoad(const ModAPI* api) {
    const int threads = api->get_config_int(kName, "threads", 16);

    char dll[MAX_PATH];
    GetModuleFileNameA(g_self, dll, MAX_PATH);
    g_list_path = dll;
    g_list_path.resize(g_list_path.find_last_of('\\') + 1);
    g_list_path += kListName;

    InitializeCriticalSection(&g_lock);
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    pNtCreateFile = reinterpret_cast<NtCreateFileFn>(GetProcAddress(nt, "NtCreateFile"));
    pNtReadFile = reinterpret_cast<NtReadFileFn>(GetProcAddress(nt, "NtReadFile"));
    pNtQueryInfo = reinterpret_cast<NtQueryInfoFn>(GetProcAddress(nt, "NtQueryInformationFile"));
    pNtClose = reinterpret_cast<NtCloseFn>(GetProcAddress(nt, "NtClose"));
    pNtSetThreadInfo = reinterpret_cast<NtSetThreadInfoFn>(GetProcAddress(nt, "NtSetInformationThread"));
    g_dds = api->get_config_int(kName, "prefetch_dds", 1) != 0;
    g_low_io = api->get_config_int(kName, "low_io_priority", 1) != 0;
    const bool nt_ok = pNtCreateFile && pNtReadFile && pNtQueryInfo && pNtClose;
    std::ifstream in(g_list_path);
    for (std::string line; std::getline(in, line);)
        if (!line.empty() && g_seen.insert(line).second) g_files.push_back(line);

    if (!api->register_asset_resolver(Resolver, nullptr)) api->log(kName, "resolver refused: no recording");
    CreateThread(nullptr, 0, Recorder, nullptr, 0, nullptr);
    for (int i = 0; i < threads && nt_ok && !g_files.empty(); ++i)
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);

    char msg[96];
    std::snprintf(msg, sizeof(msg), "prefetching %zu file(s) with %d thread(s)", g_files.size(), threads);
    api->log(kName, msg);
}
