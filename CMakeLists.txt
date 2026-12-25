cmake_minimum_required(VERSION 3.24)
project(usb-bottleneck VERSION 1.0.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# One file that runs anywhere, no runtime to install.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/W4 /WX /permissive- /utf-8 /EHsc)
add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00 WINVER=0x0A00 APP_VERSION="${PROJECT_VERSION}")

add_library(core STATIC src/facts.cpp src/descriptors.cpp src/understand.cpp src/judge.cpp src/report.cpp src/demo.cpp)
add_library(bus STATIC src/bus.cpp)
target_link_libraries(bus PUBLIC core setupapi cfgmgr32)

add_executable(usb-bottleneck WIN32 src/app.cpp src/picture.cpp src/app.rc src/app.manifest)
target_link_libraries(usb-bottleneck PRIVATE bus d2d1 dwrite dwmapi shell32 advapi32)

add_executable(usb-list src/list.cpp src/app.rc)
target_link_libraries(usb-list PRIVATE bus)

enable_testing()
add_executable(tests tests/tests.cpp)
target_include_directories(tests PRIVATE src)
target_link_libraries(tests PRIVATE core)
target_compile_definitions(tests PRIVATE HERE="${CMAKE_CURRENT_SOURCE_DIR}/tests")
add_test(NAME tests COMMAND tests)
add_executable(draw tests/draw.cpp src/picture.cpp)
target_include_directories(draw PRIVATE src)
target_link_libraries(draw PRIVATE core d2d1 dwrite windowscodecs ole32)
add_test(NAME draw COMMAND draw ${CMAKE_CURRENT_BINARY_DIR})
