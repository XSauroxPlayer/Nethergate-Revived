cmake_minimum_required(VERSION 3.24)
project(nethergate_revived C)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "The game is 32-bit: configure with -A Win32")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Our ddraw.dll: goes next to Nethergate.exe, which imports DDRAW.dll from its own folder first.
add_library(ddraw SHARED src/main.c src/display.c src/gpu.c src/help.c src/lang.c src/log.c src/ddraw.def)
set_target_properties(ddraw PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/ddraw ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/ddraw)
target_compile_definitions(ddraw PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_compile_options(ddraw PRIVATE /W3 /utf-8)
target_link_libraries(ddraw PRIVATE user32 gdi32 shell32 comdlg32 winmm d3d11 dxgi dxguid)

# The launcher: picks the language (nethergate.ini, [Game] Language) and starts Nethergate.exe.
add_executable(launcher WIN32 ../launcher/launcher.c ../launcher/launcher.manifest)
set_target_properties(launcher PROPERTIES OUTPUT_NAME NethergateRevived RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/launcher)
target_compile_definitions(launcher PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_compile_options(launcher PRIVATE /W3 /utf-8)
target_link_libraries(launcher PRIVATE comctl32 shell32)
