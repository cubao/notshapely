.PHONY: build test install package format lint lint_install benchmark clean wasm npm npm-test npm-pack npm-benchmark npm-dry-run npm-publish release_to_npm
.venv/bin/python:
	uv venv --python 3.12
build: .venv/bin/python
	uv pip install -e . pytest
benchmark: build
	uv pip install "shapely==2.2.0"
	.venv/bin/python benchmarks/geometry.py
	.venv/bin/python benchmarks/extras.py
test: build
	uv pip install "shapely==2.2.0"
	.venv/bin/python -m pytest
package:
	uv build

.PHONY: test_reuse_geojson
test_reuse_geojson:
	$(MAKE) -C reuse_geojson test NOTSHAPELY="$(CURDIR)"

.PHONY: pyodide_install pyodide_wheel
PYODIDE_PYTHON ?= 3.12
PYODIDE_BUILD_DIR ?= dist
PYODIDE = uvx --python $(PYODIDE_PYTHON) --from pyodide-cli --with pyodide-build==0.39.4 pyodide
pyodide_install:
	$(PYODIDE) config get python_version
	EMSDK_KEEP_DOWNLOADS=1 $(PYODIDE) xbuildenv install-emscripten

pyodide_wheel: SHELL := /bin/bash
pyodide_wheel: pyodide_install
	source "$$($(PYODIDE) config get emsdk_dir)/emsdk_env.sh" && \
		PATH="$$(dirname "$$EMSDK_NODE"):$$PATH" \
		$(PYODIDE) build . --exports whole_archive -o "$(PYODIDE_BUILD_DIR)"

.PHONY: release_to_pypi
MANYLINUX2014_ONLY ?= false
release_to_pypi:
	gh workflow run wheels.yml --repo cubao/notshapely --ref main \
		-f publish=true -f manylinux2014_only="$(MANYLINUX2014_ONLY)"

# ---- direct C++ WebAssembly and npm package ----
EMXX ?= em++
NODE ?= node
WASM_SOURCE := src/notshapely/wasm.cpp
WASM_DIR := wasm
WASM_MODULE := $(WASM_DIR)/notshapely.mjs
WASM_BINARY := $(WASM_DIR)/notshapely.wasm
WASM_DEPFILE := $(WASM_DIR)/notshapely.d
NPM_DIR := npm
NPM_REGISTRY ?= https://registry.npmjs.org
NPM_VERSION = $(shell "$(NODE)" -p 'require("./npm/package.json").version')
NPM_TARBALL = dist/cubao-notshapely-$(NPM_VERSION).tgz
WASM_CXXFLAGS := -std=c++17 -O3 -flto -fexceptions -I src/notshapely/include
WASM_LDFLAGS := -lembind -s MODULARIZE=1 -s EXPORT_NAME=createNotshapely -s EXPORT_ES6=1 -s ENVIRONMENT=web,node -s ALLOW_MEMORY_GROWTH=1 -s DISABLE_EXCEPTION_CATCHING=0

wasm: $(WASM_MODULE)

# em++ writes both outputs in one invocation, including under parallel make.
ifneq ($(filter wasm npm% $(WASM_DIR)/%,$(MAKECMDGOALS)),)
-include $(WASM_DEPFILE)
endif
ifneq ($(words $(wildcard $(WASM_BINARY) $(WASM_DEPFILE))),2)
.PHONY: force-wasm
$(WASM_MODULE): force-wasm
endif
$(WASM_BINARY): $(WASM_MODULE)
$(WASM_MODULE): $(WASM_SOURCE) Makefile
	@mkdir -p $(WASM_DIR)
	$(EMXX) $(WASM_CXXFLAGS) -MMD -MP -MF $(WASM_DEPFILE) -MT $@ $(WASM_SOURCE) $(WASM_LDFLAGS) -o $@

# Assemble a package from tracked JS/TS sources and the locally built module.
npm: wasm
	cp $(WASM_MODULE) $(WASM_BINARY) $(NPM_DIR)/

.PHONY: npm-test npm-pack npm-dry-run npm-publish
npm-test: npm
	$(NODE) tests/wasm/test.mjs
	NODE="$(NODE)" python3 tests/wasm/test_bindings.py

npm-benchmark: npm
	$(NODE) benchmarks/wasm/geometry.mjs

npm-pack: npm-test
	mkdir -p dist
	cd $(NPM_DIR) && npm pack --pack-destination ../dist
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
		npm install --prefix "$$tmp" --offline --ignore-scripts --no-save --no-audit --no-fund "$(abspath $(NPM_TARBALL))"; \
		$(NODE) tests/wasm/test.mjs "$$tmp/node_modules/@cubao/notshapely"

NPM_PUBLISH = npm publish "./$(NPM_TARBALL)" --ignore-scripts --access public --registry=$(NPM_REGISTRY)
npm-dry-run: npm-pack
	$(NPM_PUBLISH) --dry-run
npm-publish: npm-pack
	$(NPM_PUBLISH)

release_to_npm:
	gh workflow run npm.yml --repo cubao/notshapely --ref main -f publish=true

install: .venv/bin/python
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
		uv build --wheel --python .venv/bin/python --out-dir "$$tmp"; \
		uv pip install --python .venv/bin/python --reinstall-package notshapely "$$tmp"/notshapely-*.whl
format: lint
lint:
	uvx pre-commit run --all-files
lint_install:
	uvx pre-commit install --install-hooks
clean:
	rm -rf build dist

.PHONY: benchmark_gometry
benchmark_gometry: build
	uv pip install shapely==2.2.0 gometry==4.0.0 polyline-rs==3.0.2
	.venv/bin/python -m pytest -q tests/test_gometry.py
	RAYON_NUM_THREADS=1 .venv/bin/python benchmarks/compare_gometry.py
	@for lib in notshapely gometry shapely; do \
		RAYON_NUM_THREADS=1 .venv/bin/python benchmarks/geometry_memory.py $$lib >&2 || exit 1; \
	done

FAST_CROSSING ?= fast-crossing==0.2.1
SPATIAL_REFS = geoindex-rs==0.2.1 arro3-core==0.9.1 rstar-python==0.3.0
.PHONY: benchmark_fast_crossing benchmark_transforms benchmark_spatial
benchmark_spatial: build
	uv pip install $(SPATIAL_REFS)
	.venv/bin/python -m pytest -q tests/test_extras.py tests/test_spatial_indexes.py tests/test_geobuf_index.py
	RAYON_NUM_THREADS=1 .venv/bin/python benchmarks/compare_spatial.py

benchmark_fast_crossing: build
	uv pip install "$(FAST_CROSSING)" shapely==2.2.0 gometry==4.0.0
	.venv/bin/python -m pytest -q tests/test_fast_crossing.py
	RAYON_NUM_THREADS=1 .venv/bin/python benchmarks/compare_fast_crossing.py

benchmark_transforms: build
	uv pip install "$(FAST_CROSSING)" pybind11-coordtransform==0.1.3 mpmath==1.3.0
	.venv/bin/python -m pytest -q tests/test_coordinate_transforms.py tests/test_coordinate_transform_compat.py
	.venv/bin/python benchmarks/coordinate_transforms.py

.PHONY: benchmark_docs benchmark_docs_check
benchmark_docs: build
	uv pip install shapely==2.2.0 gometry==4.0.0 polyline-rs==3.0.2 "$(FAST_CROSSING)" pybind11-coordtransform==0.1.3 mpmath==1.3.0 $(SPATIAL_REFS)
	.venv/bin/python -m pytest -q tests/test_gometry.py tests/test_fast_crossing.py tests/test_coordinate_transforms.py tests/test_coordinate_transform_compat.py \
		tests/test_extras.py tests/test_polygon_query.py tests/test_spatial_indexes.py tests/test_geobuf_index.py tests/test_tree.py tests/test_line_windows.py
	.venv/bin/python scripts/benchmark_docs.py $(if $(BENCHMARK_RUNS),--runs "$(BENCHMARK_RUNS)") \
		$(if $(BASELINE),--baseline "$(BASELINE)" $(if $(BASELINE_REF),--baseline-ref "$(BASELINE_REF)"))

benchmark_docs_check:
	python3 scripts/benchmark_docs.py --check
