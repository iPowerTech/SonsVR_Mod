#include "log.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>

namespace sonsvr::log {

namespace {
std::mutex g_mutex;
FILE* g_file = nullptr;
} // namespace

void open(const wchar_t* directory) {
    std::lock_guard lock(g_mutex);
    if (g_file != nullptr) {
        return;
    }
    const std::wstring path = std::wstring(directory) + L"\\SonsVR.log";
    // Appended to, so a run never destroys the log of the one before. Shared for reading, so it can be
    // followed while the game runs.
    g_file = _wfsopen(path.c_str(), L"a", _SH_DENYWR);
}

void write(const char* level, const char* format, ...) {
    char message[2048];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    SYSTEMTIME now;
    GetLocalTime(&now);

    std::lock_guard lock(g_mutex);
    if (g_file == nullptr) {
        return;
    }
    fprintf(g_file, "[%02d:%02d:%02d.%03d] [%s] [%5lu] %s\n", now.wHour, now.wMinute, now.wSecond,
            now.wMilliseconds, level, GetCurrentThreadId(), message);
    // Flushed every line: the line that matters most is the last one before a crash.
    fflush(g_file);
}

} // namespace sonsvr::log
