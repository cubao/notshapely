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
