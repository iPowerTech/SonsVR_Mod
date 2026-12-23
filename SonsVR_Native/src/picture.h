#pragma once

// Pictures built into the library.

#include <windows.h>

#include <cstdint>
#include <vector>

namespace sonsvr {

// Scaled to the given size, blue first, top row first. Empty when it cannot be read.
std::vector<uint32_t> loadPicture(const wchar_t* resource, int width, int height);

} // namespace sonsvr
