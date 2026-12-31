cmake_minimum_required(VERSION 3.18)
project(reuse_geojson LANGUAGES CXX)

find_package(Python REQUIRED COMPONENTS Interpreter Development.Module)
option(NB_USE_SUBMODULE_DEPS "Use the robin-map headers bundled with nanobind 2.10" ON)
find_package(nanobind CONFIG REQUIRED)

nanobind_add_module(
    _core
    NB_DOMAIN
    reuse_geojson
    src/module.cpp)
target_compile_features(_core PRIVATE cxx_std_17)
target_include_directories(_core SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
if(WIN32)
    target_compile_definitions(_core PRIVATE NOMINMAX)
endif()
if(MSVC)
    target_compile_options(_core PRIVATE /permissive- /bigobj)
endif()

install(TARGETS _core LIBRARY DESTINATION reuse_geojson)
nanobind_add_stub(
    reuse_stubs
    MODULE
    reuse_geojson._core
    INSTALL_TIME
    PYTHON_PATH
    .
    OUTPUT
    reuse_geojson/_core.pyi)
