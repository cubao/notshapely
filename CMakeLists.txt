cmake_minimum_required(VERSION 3.18)
project(notshapely LANGUAGES CXX)

option(NOTSHAPELY_BUILD_WASM "Build the direct JavaScript/WASM bindings" OFF)
if(NOTSHAPELY_BUILD_WASM)
    if(NOT EMSCRIPTEN)
        message(FATAL_ERROR "NOTSHAPELY_BUILD_WASM requires the Emscripten toolchain. "
                            "Configure with emcmake cmake -DNOTSHAPELY_BUILD_WASM=ON.")
    endif()
    add_executable(notshapely_wasm src/notshapely/wasm.cpp)
    target_include_directories(notshapely_wasm SYSTEM PRIVATE src/notshapely/include)
    target_compile_features(notshapely_wasm PRIVATE cxx_std_17)
    target_compile_options(notshapely_wasm PRIVATE -fexceptions)
    target_link_options(
        notshapely_wasm
        PRIVATE
        "SHELL:-lembind"
        "SHELL:-s MODULARIZE=1"
        "SHELL:-s EXPORT_NAME=createNotshapely"
        "SHELL:-s EXPORT_ES6=1"
        "SHELL:-s ENVIRONMENT=web,node"
        "SHELL:-s ALLOW_MEMORY_GROWTH=1"
        "SHELL:-s DISABLE_EXCEPTION_CATCHING=0"
        "SHELL:-fexceptions")
    set_target_properties(notshapely_wasm PROPERTIES OUTPUT_NAME notshapely SUFFIX ".mjs")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/notshapely.mjs" "${CMAKE_CURRENT_BINARY_DIR}/notshapely.wasm"
            DESTINATION .)
    return()
endif()
set(CMAKE_CXX_STANDARD 17)
find_package(Python REQUIRED COMPONENTS Interpreter Development.Module)
execute_process(
    COMMAND "${Python_EXECUTABLE}" -m nanobind --cmake_dir
    OUTPUT_VARIABLE nanobind_DIR
    OUTPUT_STRIP_TRAILING_WHITESPACE)
find_package(nanobind CONFIG REQUIRED)
if(EMSCRIPTEN)
    # nanobind translates C++ exceptions into Python exceptions.
    add_compile_options(-fexceptions)
    add_link_options(-fexceptions)
endif()
nanobind_add_module(
    _core
    NOMINSIZE
    src/notshapely/bindings/main.cpp
    src/notshapely/bindings/extras.cpp
    src/notshapely/bindings/array_extras.cpp)
target_include_directories(_core SYSTEM PRIVATE src/notshapely/include)
if(WIN32)
    target_compile_definitions(_core PRIVATE NOMINMAX)
endif()
if(MSVC)
    target_compile_options(_core PRIVATE /permissive- /bigobj)
endif()
install(TARGETS _core LIBRARY DESTINATION notshapely)

if(EMSCRIPTEN)
    # stubgen imports the newly installed extension. Run it in the target interpreter shipped with the Pyodide
    # cross-build environment.
    set(Python_EXECUTABLE "$ENV{PYODIDE_INTERPRETER}")
    if(NOT Python_EXECUTABLE)
        set(Python_EXECUTABLE "$ENV{PYODIDE_ROOT}/dist/python")
    endif()
endif()
nanobind_add_stub(
    core_stubs
    MODULE
    notshapely._core
    RECURSIVE
    INSTALL_TIME
    PYTHON_PATH
    .
    OUTPUT_PATH
    notshapely)
if(EMSCRIPTEN)
    # nanobind's install-time generator does not propagate a failed import.
    install(
        CODE [[
        foreach(stub __init__ extras)
            if(NOT EXISTS "${CMAKE_INSTALL_PREFIX}/notshapely/_core/${stub}.pyi")
                message(FATAL_ERROR "Pyodide stub generation failed for ${stub}.pyi. Check the Node.js version.")
            endif()
        endforeach()
    ]])
endif()
install(FILES src/notshapely/py.typed DESTINATION notshapely)
