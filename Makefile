.PHONY: build test install package format lint clean
.venv/bin/python:
	uv venv --python 3.12
build: .venv/bin/python
	uv pip install -e . pytest
test: build
	cmake -S tests -B build/native
	cmake --build build/native
	build/native/native-test
	.venv/bin/python -m pytest
package:
	uv build
install: package .venv/bin/python
	uv pip install --reinstall-package notshapely dist/notshapely-0.1.0-*.whl
format:
	uvx pre-commit run --all-files
lint:
	uvx ruff check src/notshapely/__init__.py tests
	uvx clang-format --dry-run --Werror src/notshapely/bindings/*.cpp tests/native.cpp src/notshapely/include/api.hpp src/notshapely/include/geobuf/*.hpp src/notshapely/include/mapbox/geojson.hpp
	uvx --with pyyaml --from cmakelang cmake-format --check CMakeLists.txt tests/CMakeLists.txt
clean:
	rm -rf build dist
