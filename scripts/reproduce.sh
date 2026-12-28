#!/bin/bash
# reproduce.sh [engine,engine...]: from a clean clone to the published scores.
# Builds the open engines, fetches the clips and models, scores the held-out
# set and fails if any mean differs from results/scores.csv by more than the
# tolerance in bench/report.py. Needs cmake, a C and C++ compiler, uv or
# python3.13, 1.5 GB of disk. Without arguments: every open engine.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p work
export OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1
scripts/fetch-deps.sh
cmake -B build && cmake --build build -j"$(nproc)"
if [ ! -x .venv/bin/python ]; then
    if command -v uv >/dev/null; then uv venv -p 3.13 .venv; uv pip install -p .venv/bin/python -r bench/requirements.txt
    else python3.13 -m venv .venv; .venv/bin/pip install -r bench/requirements.txt; fi
fi
.venv/bin/python tests/scores.py
python3 bench/fetch_data.py
python3 bench/fetch_models.py
.venv/bin/python bench/bench.py --split test ${1:+--engines "$1"} --jobs "${JOBS:-$(nproc)}" --out work/reproduce.json > work/reproduce.md
.venv/bin/python bench/report.py --verify work/reproduce.json
.venv/bin/python bench/report.py --check
