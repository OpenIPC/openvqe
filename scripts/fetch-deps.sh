#!/bin/bash
# Fetch the open engines at pinned commits into deps/ (not committed).
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p deps
again() { # try a download six times: a busy server is not a failed build
    local wait=2
    until "$@"; do
        [ $wait -le 32 ] || return 1
        echo "again in $wait s: $*" >&2; sleep $wait; wait=$((wait * 2))
    done
}
get() { # name url commit
    if [ ! -d "deps/$1/.git" ]; then
        git init -q "deps/$1"
        git -C "deps/$1" remote add origin "$2"
    fi
    git -C "deps/$1" cat-file -e "$3^{commit}" 2>/dev/null || again git -C "deps/$1" fetch -q --depth 1 origin "$3"
    git -C "deps/$1" checkout -q "$3"
}
get speexdsp https://github.com/xiph/speexdsp 47354aa4ad3d67602f04d2e5d41d0b789dd49a97
get rnnoise https://github.com/xiph/rnnoise 70f1d256acd4b34a572f999a05c87bf00b67730d
get rnnoise01 https://github.com/xiph/rnnoise 6cbfd53eb348a8d394e0757b4025c6ded34eb2b6
get gtcrn https://github.com/Xiaobin-Rong/gtcrn 502ebfab64da7c4a9af78dcb9c6ceef1ebb01c73
get webrtc https://gitlab.freedesktop.org/pulseaudio/webrtc-audio-processing.git e882a5442ac22c93648e12837248d651d18b9247
# RNNoise 0.2 keeps its weights outside git, 58 MB named by their SHA-256.
# Ask for them with --rnnoise-0.2; rnnoise01 (v0.1.1) needs nothing.
if [ "${1:-}" = --rnnoise-0.2 ] && [ ! -f deps/rnnoise/src/rnnoise_data.c ]; then
    cd deps/rnnoise
    h=$(cat model_version)
    again curl -fsSLo model.tgz "https://media.xiph.org/rnnoise/models/rnnoise_data-$h.tar.gz"
    echo "$h  model.tgz" | sha256sum -c --quiet
    tar xzf model.tgz
fi
