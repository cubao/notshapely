cmake_minimum_required(VERSION 3.18)
project(notshapely LANGUAGES CXX)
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
