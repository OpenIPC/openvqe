#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""wer.py [cond,cond...] [engines,...]: words a recogniser gets wrong in each
engine's 16 kHz test output, against what it hears in the clean clip. Needs
bench/requirements-wer.txt in an environment of its own and a finished
bench.py run. Keeps transcripts in work/asr. The engines it measured replace
their rows in results/wer.csv."""
import csv, hashlib, os, pathlib, re, sys, wave
import numpy as np
from faster_whisper import WhisperModel
ROOT = pathlib.Path(__file__).resolve().parent.parent
MODEL, REVISION = 'mobiuslabsgmbh/faster-whisper-large-v3-turbo', '0a363e9161cbc7ed1431c9597a8ceaf0c4f78fcf'
conds = (sys.argv[1] if len(sys.argv) > 1 else 'snr-5,snr5').split(',')
only = sys.argv[2].split(',') if len(sys.argv) > 2 else None
keep = ROOT / 'work/asr'; keep.mkdir(parents=True, exist_ok=True); model = None
def pcm(p):
    with wave.open(str(p)) as w: return np.frombuffer(w.readframes(w.getnframes()), '<i2').astype('f4') / 32768
def hear(p):
    global model
    f = keep / (hashlib.sha256(p.read_bytes()).hexdigest()[:24] + '.txt')
    if not f.exists():
        model = model or WhisperModel(MODEL, revision=REVISION, device=os.environ.get('ASR_DEVICE', 'cpu'), compute_type='int8', cpu_threads=6)
        s, _ = model.transcribe(pcm(p), language='en', beam_size=1, condition_on_previous_text=False, vad_filter=False)
        f.write_text(' '.join(x.text for x in s))
    return re.sub(r"[^a-z0-9' ]", ' ', f.read_text().lower()).split()
def edits(a, b):
    d = list(range(len(b) + 1))
    for i, x in enumerate(a, 1):
        p, d[0] = d[0], i
        for j, y in enumerate(b, 1): p, d[j] = d[j], min(d[j] + 1, d[j - 1] + 1, p + (x != y))
    return d[-1]
clips = sorted(p.stem.split('_')[0] for p in (ROOT / 'work/cases/test/ns/snr5').glob('*_16000.ref.wav'))
engines = only or sorted(p.name for p in (ROOT / 'work/out/test').iterdir() if (p / 'ns').is_dir())
res = {}
for c in conds:
    ref = {k: hear(ROOT / f'work/cases/test/ns/{c}/{k}_16000.ref.wav') for k in clips}
    n = sum(map(len, ref.values()))
    for e in engines:
        out = {k: max((ROOT / 'work/out/test' / e / 'ns' / c).glob(f'{k}_16000_*.wav'), key=lambda p: p.stat().st_mtime, default=None) for k in clips}
        if None in out.values(): continue
        err = {k: edits(ref[k], hear(out[k])) for k in clips}; w = 100 * sum(err.values()) / n
        res |= {(e, c, k): (len(ref[k]), err[k]) for k in clips}
        print(f'{c:6} {e:16} WER {w:5.1f} %  ({n} words)', flush=True)
F = ROOT / 'results/wer.csv'
old = {(r['engine'], r['cond'], r['clip']): (r['words'], r['errors']) for r in csv.DictReader(F.open())} if F.exists() else {}
with F.open('w', newline='') as f:
    w = csv.writer(f, lineterminator='\n'); w.writerow(('engine', 'cond', 'clip', 'words', 'errors'))
    done = {k[:2] for k in res}  # an engine heard again loses all its old clips
    w.writerows(k + v for k, v in sorted(({k: v for k, v in old.items() if k[:2] not in done} | res).items()))
