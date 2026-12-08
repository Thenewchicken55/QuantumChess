cmake_minimum_required(VERSION 3.30.0)
project(QuantumChess LANGUAGES CXX)

# --- Build type ---------------------------------------------------------------
# Default to Release; let users override with -DCMAKE_BUILD_TYPE=Debug.
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# --- C++ standard ------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Useful for clangd / IDE tooling.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# --- Compiler warnings -------------------------------------------------------
# A pragmatic set: catches real bugs (shadowing, virtual dtors, missing
# overrides) without the noise of -Wconversion/-Wsign-conversion/-Wold-style-cast
# which are pervasive when interop-ing with raylib's float/int C API.
add_library(qc_warnings INTERFACE)
if(MSVC)
    target_compile_options(qc_warnings INTERFACE /W4 /permissive-)
else()
    target_compile_options(qc_warnings INTERFACE
        -Wall -Wextra -Wpedantic
        -Wshadow -Wnon-virtual-dtor -Woverloaded-virtual
        -Wmissing-field-initializers
    )
endif()

# --- raylib (pinned to a stable tag, not master) ------------------------------
include(FetchContent)
set(FETCHCONTENT_QUIET FALSE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    raylib
    GIT_REPOSITORY "https://github.com/raysan5/raylib.git"
    GIT_TAG        "5.5"
    GIT_PROGRESS   TRUE
)
FetchContent_MakeAvailable(raylib)

# --- Main executable ----------------------------------------------------------
add_executable(${PROJECT_NAME} "src/main/main.cpp")

# Convenience target: build and run the produced binary, from the source dir so
# the relative "assets/" paths resolve regardless of where the binary lives.
add_custom_target(run
    COMMAND $<TARGET_FILE:${PROJECT_NAME}>
    DEPENDS ${PROJECT_NAME}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

file(GLOB MainSources   "src/main/*.cpp")
file(GLOB PieceSources  "src/pieces/*.cpp")
target_sources(${PROJECT_NAME} PRIVATE ${MainSources} ${PieceSources})

target_include_directories(${PROJECT_NAME} PRIVATE
    include/main
    include/pieces
)

target_link_libraries(${PROJECT_NAME} PRIVATE raylib qc_warnings)
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_17)

# macOS: raylib needs the frameworks linked.
if(APPLE)
    find_library(OPENGL_LIBRARY OpenGL)
    target_link_libraries(${PROJECT_NAME} PRIVATE ${OPENGL_LIBRARY})
endif()

# Windows: NetworkManager uses Winsock2 (see network.cpp).
if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE ws2_32)
    # Embeds packaging/windows/icon.ico as the .exe's icon (Explorer, taskbar,
    # Alt-Tab) — see packaging/windows/app.rc.
    target_sources(${PROJECT_NAME} PRIVATE packaging/windows/app.rc)
endif()

# --- Install ------------------------------------------------------------------
install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION bin)
install(DIRECTORY assets DESTINATION share/quantumchess)

# --- Tests ---------------------------------------------------------------------
# Board's quantum mechanics (docs/QUANTUM_SPEC.md §11 Phase Q5), exercised with
# a small dependency-free harness (tests/test_main.cpp) rather than Catch2 —
# no network access was available to FetchContent it when this was written.
# Board/Piece don't depend on raylib, so this target doesn't link it either.
enable_testing()

add_executable(QuantumChessTests
    tests/test_main.cpp
    src/main/board.cpp
    src/main/types.cpp
    ${PieceSources}
)
target_include_directories(QuantumChessTests PRIVATE include/main include/pieces)
target_link_libraries(QuantumChessTests PRIVATE qc_warnings)
target_compile_features(QuantumChessTests PRIVATE cxx_std_17)

add_test(NAME quantum_chess_tests COMMAND QuantumChessTests)

add_custom_target(run_tests
    COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} -C $<CONFIG> --output-on-failure
    DEPENDS QuantumChessTests
)
