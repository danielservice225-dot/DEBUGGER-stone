cmake_minimum_required(VERSION 3.20)
project(DEBUGGER_stone VERSION 0.1.0 LANGUAGES CXX)

option(DEBUGGER_STONE_BUILD_GUI "Build the Qt 6 desktop interface when available" ON)
option(DEBUGGER_STONE_BUILD_TESTS "Build unit tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(debugger_core
    src/core/binary_inspector.cpp
    src/core/hex_view.cpp
)
target_include_directories(debugger_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(debugger_core PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(debugger_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(debugger_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(debugger-cli src/cli/main.cpp)
target_link_libraries(debugger-cli PRIVATE debugger_core)

if(DEBUGGER_STONE_BUILD_GUI)
    find_package(Qt6 QUIET COMPONENTS Widgets)
    if(Qt6_FOUND)
        add_executable(debugger-gui
            src/gui/main.cpp
            src/gui/main_window.cpp
            src/gui/main_window.hpp
        )
        target_link_libraries(debugger-gui PRIVATE debugger_core Qt6::Widgets)
        set_target_properties(debugger-gui PROPERTIES AUTOMOC ON)
    else()
        message(STATUS "Qt 6 Widgets not found; desktop GUI target will be skipped.")
    endif()
endif()

if(DEBUGGER_STONE_BUILD_TESTS)
    enable_testing()
    add_executable(debugger-core-tests tests/core_tests.cpp)
    target_link_libraries(debugger-core-tests PRIVATE debugger_core)
    add_test(NAME debugger-core-tests COMMAND debugger-core-tests)
endif()
