cmake_minimum_required(VERSION 3.20)
project(DEBUGGER_stone VERSION 0.3.0 LANGUAGES C CXX)

option(DEBUGGER_STONE_BUILD_GUI "Build the Qt 6 desktop interface when available" ON)
option(DEBUGGER_STONE_BUILD_TESTS "Build unit tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
set(CAPSTONE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CAPSTONE_BUILD_CSTOOL OFF CACHE BOOL "" FORCE)
set(CAPSTONE_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(CAPSTONE_BUILD_STATIC ON CACHE BOOL "" FORCE)
FetchContent_Declare(capstone
    GIT_REPOSITORY https://github.com/capstone-engine/capstone.git
    GIT_TAG 5.0.3
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(capstone)

add_library(debugger_core
    src/core/binary_inspector.cpp
    src/core/hex_view.cpp
    src/core/disassembler.cpp
    src/core/binary_parser.cpp
)
target_include_directories(debugger_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(debugger_core PUBLIC cxx_std_20)
target_link_libraries(debugger_core PRIVATE capstone)

if(MSVC)
    target_compile_options(debugger_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(debugger_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(debugger-cli src/cli/main.cpp)
target_link_libraries(debugger-cli PRIVATE debugger_core)

if(DEBUGGER_STONE_BUILD_GUI)
    if(ANDROID)
        find_package(Qt6 6.8 REQUIRED COMPONENTS Core Widgets)
    else()
        find_package(Qt6 QUIET COMPONENTS Widgets)
    endif()
    if(Qt6_FOUND OR ANDROID)
        if(ANDROID)
            qt_add_executable(debugger-gui
                MANUAL_FINALIZATION
                src/gui/main.cpp
                src/gui/main_window.cpp
                src/gui/main_window.hpp
                src/gui/android_local_debugger.cpp
                src/gui/android_local_debugger.hpp
            )
        else()
            if(APPLE)
                add_executable(debugger-gui MACOSX_BUNDLE
                    src/gui/main.cpp
                    src/gui/main_window.cpp
                    src/gui/main_window.hpp
                )
                set_target_properties(debugger-gui PROPERTIES
                    MACOSX_BUNDLE_BUNDLE_NAME "DEBUGGER-stone"
                    MACOSX_BUNDLE_GUI_IDENTIFIER "org.debuggerstone.desktop"
                )
            else()
                add_executable(debugger-gui
                    src/gui/main.cpp
                    src/gui/main_window.cpp
                    src/gui/main_window.hpp
                )
            endif()
            target_sources(debugger-gui PRIVATE src/gui/debug_adapter_client.cpp src/gui/debug_adapter_client.hpp src/gui/debugger_panels.cpp src/gui/debugger_panels.hpp)
        endif()
        target_link_libraries(debugger-gui PRIVATE debugger_core Qt6::Widgets)
        set_target_properties(debugger-gui PROPERTIES AUTOMOC ON)
        if(ANDROID)
            set_target_properties(debugger-gui PROPERTIES
                QT_ANDROID_PACKAGE_NAME "org.debuggerstone.app"
                QT_ANDROID_APP_NAME "DEBUGGER stone"
                QT_ANDROID_VERSION_CODE 1
                QT_ANDROID_VERSION_NAME "0.4.0"
            )
            qt_finalize_executable(debugger-gui)
        endif()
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
