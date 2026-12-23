// Starts the IL2CPP runtime of an installed copy of the game, without the game, and checks that every
// class, method and field the mod relies on is there with the expected signature and layout.
//
//     resolve_test "D:\Games\Sons Of The Forest"
//
// Details go to SonsVR.log in the current directory.

#include "il2cpp_api.h"
#include "log.h"
#include "unity.h"

#include <windows.h>

#include <cstdio>
#include <string>

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        puts("usage: resolve_test <game folder>");
        return 2;
    }
    const std::wstring game = argv[1];
    wchar_t here[MAX_PATH];
    GetCurrentDirectoryW(MAX_PATH, here);
    sonsvr::log::open(here);

    HMODULE assembly =
        LoadLibraryExW((game + L"\\GameAssembly.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (assembly == nullptr) {
        printf("Could not load GameAssembly.dll: error %lu\n", GetLastError());
        return 2;
    }
    const std::wstring data = game + L"\\SonsOfTheForest_Data\\il2cpp_data";
    char dataUtf8[MAX_PATH * 3];
    WideCharToMultiByte(CP_UTF8, 0, data.c_str(), -1, dataUtf8, sizeof(dataUtf8), nullptr, nullptr);
    const auto setDataDir = reinterpret_cast<void (*)(const char*)>(GetProcAddress(assembly, "il2cpp_set_data_dir"));
    const auto init = reinterpret_cast<int (*)(const char*)>(GetProcAddress(assembly, "il2cpp_init"));
    if (setDataDir == nullptr || init == nullptr) {
        puts("GameAssembly.dll does not export the runtime entry points");
        return 2;
    }
    setDataDir(dataUtf8);
    init("SonsVR resolve test");

    const bool ok = sonsvr::il2cpp::bind(assembly) && sonsvr::unity::resolve(false);
    puts(ok ? "ALL RESOLVED" : "MISMATCH, see SonsVR.log");
    fflush(stdout);
    // The runtime has threads of its own by now and is not meant to be shut down from here.
    TerminateProcess(GetCurrentProcess(), ok ? 0u : 1u);
    return 0;
}
