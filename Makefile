.PHONY: build test install package format lint lint_install benchmark clean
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
install: package .venv/bin/python
	uv pip install --reinstall-package notshapely dist/notshapely-0.2.0-*.whl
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
