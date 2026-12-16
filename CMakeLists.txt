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
install(TARGETS _core LIBRARY DESTINATION notshapely)
execute_process(
    COMMAND "${Python_EXECUTABLE}" -c "import boost_headers; print(boost_headers.get_include())"
    OUTPUT_VARIABLE BOOST_SUPPORT
    OUTPUT_STRIP_TRAILING_WHITESPACE)
target_include_directories(_core SYSTEM PRIVATE "${BOOST_SUPPORT}")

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
