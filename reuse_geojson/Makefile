.PHONY: build package test clean
.DEFAULT_GOAL := build

PYTHON ?= 3.12
NOTSHAPELY ?= notshapely
VENV_PYTHON = .venv/bin/python

$(VENV_PYTHON):
	uv venv --python $(PYTHON)

build: $(VENV_PYTHON)
	uv pip install --python $(VENV_PYTHON) .

package: $(VENV_PYTHON)
	uv build --python $(VENV_PYTHON)

# uv build compiles the wheel from the sdist, exercising the packaged headers.
test: package
	uv pip install --python $(VENV_PYTHON) pytest "$(NOTSHAPELY)"
	uv pip install --python $(VENV_PYTHON) --no-index --find-links dist --reinstall reuse-geojson
	$(VENV_PYTHON) -m pytest -q

clean:
	rm -rf build dist .pytest_cache
