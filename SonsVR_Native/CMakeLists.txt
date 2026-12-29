cmake_minimum_required(VERSION 3.24)
project(SonsVR_Native LANGUAGES C CXX ASM_MASM RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT: the mod must not need a redistributable on the player's machine.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

FetchContent_Declare(minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG c3fcafdc10146beb5919319d0683e44e3c30d537 # v1.3.4
)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_API_LAYERS OFF CACHE BOOL "" FORCE)
set(DYNAMIC_LOADER OFF CACHE BOOL "" FORCE)
FetchContent_Declare(openxr
    GIT_REPOSITORY https://github.com/KhronosGroup/OpenXR-SDK.git
    GIT_TAG release-1.1.65
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(minhook openxr)
# The loader picks the DLL runtime for itself whatever the project says.
set_target_properties(openxr_loader PROPERTIES MSVC_RUNTIME_LIBRARY "${CMAKE_MSVC_RUNTIME_LIBRARY}")

# The proxy forwards every export of the system winhttp.dll. The thunks are generated from a plain
# list of names so that nothing has to be maintained by hand.
file(STRINGS proxy_exports.txt PROXY_EXPORTS)
set(PROXY_ASM ".data\nEXTERN g_proxyTable:QWORD\n.code\n")
set(PROXY_DEF "LIBRARY winhttp\nEXPORTS\n")
set(PROXY_INC "")
set(index 0)
foreach(name IN LISTS PROXY_EXPORTS)
    math(EXPR offset "${index} * 8")
    string(APPEND PROXY_ASM "proxy_${name} PROC\n    jmp QWORD PTR [g_proxyTable + ${offset}]\nproxy_${name} ENDP\n")
    string(APPEND PROXY_DEF "    ${name}=proxy_${name}\n")
    string(APPEND PROXY_INC "    \"${name}\",\n")
    math(EXPR index "${index} + 1")
endforeach()
string(APPEND PROXY_ASM "END\n")
set(GEN ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(CONFIGURE OUTPUT ${GEN}/proxy.asm CONTENT "${PROXY_ASM}" @ONLY)
file(CONFIGURE OUTPUT ${GEN}/proxy.def CONTENT "${PROXY_DEF}" @ONLY)
file(CONFIGURE OUTPUT ${GEN}/proxy_names.inc CONTENT "${PROXY_INC}" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS proxy_exports.txt)

# Everything that does not depend on being loaded as a proxy, so the offline tests can link it too.
add_library(sonsvr_core STATIC
    src/config.cpp
    src/effects.cpp
    src/gameplay.cpp
    src/hands.cpp
    src/aim.cpp
    src/cheats.cpp
    src/reload.cpp
    src/grasp.cpp
    src/haptics.cpp
    src/height.cpp
    src/dark_edges.cpp
    src/hook.cpp
    src/il2cpp_api.cpp
    src/input.cpp
    src/inventory.cpp
    src/labels.cpp
    src/log.cpp
    src/panel.cpp
    src/picture.cpp
    src/player.cpp
    src/pointer.cpp
    src/settings_panel.cpp
    src/simulator.cpp
    src/solid.cpp
    src/stereo.cpp
    src/reach.cpp
    src/throwing.cpp
    src/two_hands.cpp
    src/carry.cpp
    src/building.cpp
    src/unity.cpp
    src/xr_runtime.cpp
)
target_include_directories(sonsvr_core PUBLIC src)
target_link_libraries(sonsvr_core PUBLIC minhook OpenXR::openxr_loader OpenXR::headers d3d11 dxgi gdi32 ole32 windowscodecs)
target_compile_definitions(sonsvr_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_compile_options(sonsvr_core PUBLIC $<$<COMPILE_LANGUAGE:CXX>:/W4 /EHsc /permissive- /utf-8>)

add_library(sonsvr SHARED src/dllmain.cpp src/resources.rc ${GEN}/proxy.asm ${GEN}/proxy.def)
target_include_directories(sonsvr PRIVATE ${GEN})
target_link_libraries(sonsvr PRIVATE sonsvr_core)
set_target_properties(sonsvr PROPERTIES OUTPUT_NAME winhttp)
# The COM entry points of winhttp.dll are forwarded like everything else; the linker has an opinion.
target_link_options(sonsvr PRIVATE /IGNORE:4104)

add_executable(math_test tests/math_test.cpp)
target_link_libraries(math_test PRIVATE sonsvr_core)
add_executable(resolve_test tests/resolve_test.cpp)
target_link_libraries(resolve_test PRIVATE sonsvr_core)

enable_testing()
add_test(NAME math COMMAND math_test)
