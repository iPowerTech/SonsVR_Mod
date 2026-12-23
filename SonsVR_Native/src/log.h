#pragma once

namespace sonsvr::log {

// Opens SonsVR.log next to the game executable. Until then, messages are dropped.
void open(const wchar_t* directory);
void write(const char* level, const char* format, ...);

} // namespace sonsvr::log

#define LOG_INFO(...) ::sonsvr::log::write("INFO", __VA_ARGS__)
#define LOG_WARN(...) ::sonsvr::log::write("WARN", __VA_ARGS__)
#define LOG_ERROR(...) ::sonsvr::log::write("ERROR", __VA_ARGS__)
