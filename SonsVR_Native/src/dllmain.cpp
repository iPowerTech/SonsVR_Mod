// Entry point. The DLL is named winhttp.dll and sits next to the game, where UnityPlayer.dll loads it
// in place of the system library. Every export is forwarded to the real one.

#include "config.h"
#include "il2cpp_api.h"
#include "log.h"
#include "stereo.h"
#include "unity.h"

#include <windows.h>

#include <cstring>
#include <string>

namespace {

const char* const kProxyNames[] = {
#include "proxy_names.inc"
};
constexpr size_t kProxyCount = sizeof(kProxyNames) / sizeof(kProxyNames[0]);

} // namespace

// Read by the generated thunks in proxy.asm.
extern "C" {
extern void* g_proxyTable[];
void* g_proxyTable[kProxyCount] = {};
}

namespace {

std::wstring g_gameDirectory;

void __stdcall missingExport() {
    LOG_ERROR("A winhttp function this Windows version does not have was called");
}

bool bindSystemLibrary() {
    wchar_t path[MAX_PATH];
    GetSystemDirectoryW(path, MAX_PATH);
    wcscat_s(path, L"\\winhttp.dll");
    HMODULE real = LoadLibraryW(path);
    if (real == nullptr) {
        return false;
    }
    for (size_t i = 0; i < kProxyCount; ++i) {
        FARPROC function = GetProcAddress(real, kProxyNames[i]);
        g_proxyTable[i] =
            function != nullptr ? reinterpret_cast<void*>(function) : reinterpret_cast<void*>(&missingExport);
    }
    return true;
}

// MelonLoader ships as version.dll in the same folder. The two must never patch the same game.
bool melonLoaderPresent() {
    return GetFileAttributesW((g_gameDirectory + L"\\version.dll").c_str()) != INVALID_FILE_ATTRIBUTES &&
           GetFileAttributesW((g_gameDirectory + L"\\MelonLoader").c_str()) != INVALID_FILE_ATTRIBUTES;
}

void installOnce() {
    static bool done = false;
    if (done) {
        return;
    }
    done = true;
    LOG_INFO("IL2CPP runtime ready");
    if (sonsvr::il2cpp::bind(GetModuleHandleW(L"GameAssembly.dll")) && sonsvr::unity::resolve(true) &&
        sonsvr::stereo::install()) {
        LOG_INFO("SonsVR installed");
    } else {
        LOG_ERROR("SonsVR does not match this version of the game and stays off");
    }
}

// The engine knows two spellings of the same call and which one it uses depends on the platform.
int (*g_originalInit)(const char*) = nullptr;
int (*g_originalInitUtf16)(const wchar_t*) = nullptr;

int hookedInit(const char* domainName) {
    const int result = g_originalInit(domainName);
    installOnce();
    return result;
}

int hookedInitUtf16(const wchar_t* domainName) {
    const int result = g_originalInitUtf16(domainName);
    installOnce();
    return result;
}

FARPROC WINAPI hookedGetProcAddress(HMODULE module, LPCSTR name) {
    FARPROC function = GetProcAddress(module, name);
    const bool byName = (reinterpret_cast<uintptr_t>(name) >> 16) != 0;
    if (function == nullptr || !byName) {
        return function;
    }
    if (strcmp(name, "il2cpp_init") == 0) {
        g_originalInit = reinterpret_cast<decltype(g_originalInit)>(function);
        return reinterpret_cast<FARPROC>(&hookedInit);
    }
    if (strcmp(name, "il2cpp_init_utf16") == 0) {
        g_originalInitUtf16 = reinterpret_cast<decltype(g_originalInitUtf16)>(function);
        return reinterpret_cast<FARPROC>(&hookedInitUtf16);
    }
    return function;
}

// UnityPlayer.dll fetches the entry point of the runtime by name, so replacing its import of GetProcAddress is enough to
// get control on the main thread at the exact moment the runtime becomes usable. It also avoids
// patching any code from inside DllMain.
bool interceptRuntimeStart() {
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(L"UnityPlayer.dll"));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const auto& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto* library = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress);
         library->Name != 0; ++library) {
        if (_stricmp(reinterpret_cast<const char*>(base + library->Name), "kernel32.dll") != 0) {
            continue;
        }
        const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + library->OriginalFirstThunk);
        auto* addresses = reinterpret_cast<IMAGE_THUNK_DATA*>(base + library->FirstThunk);
        for (; names->u1.AddressOfData != 0; ++names, ++addresses) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) {
                continue;
            }
            const auto* import = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (strcmp(import->Name, "GetProcAddress") != 0) {
                continue;
            }
            DWORD protection = 0;
            if (!VirtualProtect(&addresses->u1.Function, sizeof(void*), PAGE_READWRITE, &protection)) {
                return false;
            }
            addresses->u1.Function = reinterpret_cast<ULONGLONG>(&hookedGetProcAddress);
            VirtualProtect(&addresses->u1.Function, sizeof(void*), protection, &protection);
            return true;
        }
    }
    return false;
}

void start() {
    // Helper processes such as the crash handler share the folder; only the game is of interest.
    if (GetModuleHandleW(L"UnityPlayer.dll") == nullptr) {
        return;
    }
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    g_gameDirectory = path;
    g_gameDirectory.resize(g_gameDirectory.find_last_of(L'\\'));

    sonsvr::log::open(g_gameDirectory.c_str());
    LOG_INFO("======== SonsVR native, new session ========");
    sonsvr::loadConfig(g_gameDirectory.c_str());
    if (!sonsvr::g_config.enabled) {
        LOG_INFO("Disabled in SonsVR.ini");
    } else if (melonLoaderPresent()) {
        LOG_WARN("MelonLoader (version.dll) is installed in this folder: staying off");
    } else if (!interceptRuntimeStart()) {
        LOG_ERROR("Could not intercept the start of the IL2CPP runtime");
    }
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(instance);
        if (!bindSystemLibrary()) {
            return FALSE;
        }
        start();
    }
    return TRUE;
}
