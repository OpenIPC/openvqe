# OpenVQE

IP cameras clean up their microphone with voice-quality engines (noise
reduction, echo cancellation, gain control) that come as binaries from each
chip vendor, or not at all. OpenVQE asks whether one open, configurable engine
can replace them, and measures the answer before writing it.

**Status: the benchmark works and has [first results](docs/results.md), vendor
engines included; the engine does echo, noise and gain, and has
[a list of what it still lacks](docs/spec.md).** The bench runs existing engines
on the same clips and scores them. Ideas, corrections to
the method and new engines are welcome as issues and pull requests.

## Run it

```sh
scripts/fetch-deps.sh                      # open engines, at pinned commits
cmake -B build && cmake --build build -j4
ctest --test-dir build                     # quick checks, no dataset needed

python3 -m venv .venv && .venv/bin/pip install -r bench/requirements.txt
python3 bench/fetch_data.py                # 313 MB, each clip checked by SHA-256
python3 bench/fetch_models.py
.venv/bin/python bench/bench.py            # held-out set; --split tune while developing
.venv/bin/python bench/check_metrics.py    # do the scores rank known damage correctly?
```

One command does all of it from a clean clone and compares every score with the
published ones:

```sh
scripts/reproduce.sh                       # or: scripts/reproduce.sh openvqe
```

Scores are kept in `work/`, so a second run only does what changed.

## What is here

| Path | |
|---|---|
| `include/openvqe.h`, `src/` | the engine: echo cancellation, noise reduction, high-pass and gain control, 8 and 16 kHz; `openvqe.c` in floating point, `fixed.c` the same in integers for processors without it |
| `engines/` | SpeexDSP, WebRTC (NS, AEC, AECM, AGC), RNNoise, GTCRN and a passthrough, one program each |
| `bench/` | dataset list, test cases, scores, report |
| `results/` | every published figure as data; the tables are generated from it |
| `docs/spec.md` | what the engine has to reach, how each point is checked, what is not met yet |
| `docs/protocol.md` | how to add an engine, in this repository or outside it |
| `docs/method.md` | what is measured, and what the numbers cannot tell you |
| `docs/dataset.md` | where the clips come from and their licences |

An engine is any program that reads and writes WAV files. One you cannot
publish can still be measured: keep it elsewhere and pass `--registry`.

BSD-3-Clause. Code from papers and permissively licensed projects is welcome;
code or constants derived from a vendor binary are not.
