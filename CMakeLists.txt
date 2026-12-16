cmake_minimum_required(VERSION 3.18)
project(notshapely LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
find_package(Python REQUIRED COMPONENTS Interpreter Development.Module)
execute_process(
    COMMAND "${Python_EXECUTABLE}" -m nanobind --cmake_dir
    OUTPUT_VARIABLE nanobind_DIR
    OUTPUT_STRIP_TRAILING_WHITESPACE)
find_package(nanobind CONFIG REQUIRED)
nanobind_add_module(_core src/notshapely/bindings/main.cpp src/notshapely/bindings/extras.cpp)
target_include_directories(_core SYSTEM PRIVATE src/notshapely/include)
if(WIN32)
    target_compile_definitions(_core PRIVATE NOMINMAX)
endif()
if(MSVC)
    target_compile_options(_core PRIVATE /permissive- /bigobj)
endif()
install(TARGETS _core LIBRARY DESTINATION notshapely)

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
install(FILES src/notshapely/py.typed DESTINATION notshapely)
