#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Build the test cases, run every engine on them, score, and report.

    bench.py [--split tune|test] [--engines a,b] [--registry more.json]...
             [--limit N] [--jobs N] [--out results.json]

A registry maps an engine name to its command and to the --set keys it gets
for each task ("ns", "aec", "hpf", "agc"); an engine without a task's key skips that task.
Private engines come from an extra --registry, so nothing about them has to
be in this repository. docs/method.md explains every number."""
import argparse, concurrent.futures as cf, functools, hashlib, json, os, pathlib, subprocess, sys, warnings
import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, correlate, lfilter, resample_poly, sosfilt

ROOT = pathlib.Path(__file__).resolve().parent.parent
warnings.filterwarnings('ignore')
FS = 16000
# name: (SNR dB, active speech level dBFS)
# agc: (level dBFS in the first half, in the second); the second is scored
AGC_CONDS = {'in-46': (-46, -46), 'in-36': (-36, -36), 'in-26': (-26, -26), 'in-16': (-16, -16), 'shout': (-40, -12)}
NS_CONDS = {'snr-5': (-5, -26), 'snr5': (5, -26), 'snr15': (15, -26), 'quiet': (5, -46)}
CLICK_CONDS = {'soft': 6, 'loud': 18}  # a click's jump, dB over the talker's RMS

def load(p):
    r, x = wavfile.read(p)
    x = x.astype(np.float64) / 32768
    return x if r == FS else resample_poly(x, FS, r)

def save(p, x, rate):
    p.parent.mkdir(parents=True, exist_ok=True)
    if rate != FS: x = resample_poly(x, rate, FS)
    wavfile.write(p, rate, np.clip(np.round(x * 32768), -32768, 32767).astype(np.int16))

def active_rms(x):
    """RMS over the 20 ms frames within 30 dB of the loudest."""
    f = x[:len(x) // 320 * 320].reshape(-1, 320)
    e = (f ** 2).mean(1)
    return float(np.sqrt(e[e > e.max() * 1e-3].mean()) + 1e-12)

def onset(x):
    """0.1 s before the first 20 ms within 25 dB of the loudest"""
    e = (x[:len(x) // 320 * 320].reshape(-1, 320) ** 2).mean(1)
    return max(0, int(np.argmax(e > e.max() / 316)) * 320 - FS // 10)

def bulk_delay(far, mic):
    """Samples by which the echo lags the reference, from whitened correlation."""
    n = 1 << int(np.ceil(np.log2(len(far) + len(mic))))
    c = np.fft.rfft(mic, n) * np.conj(np.fft.rfft(far, n))
    r = np.fft.irfft(c / (np.abs(c) + 1e-9), n)
    return int(np.argmax(np.abs(r[:FS])))

def clicks(k, n):
    """Two clicks in every period, as electronics that wakes and sleeps to a
    clock puts into a microphone's wiring: for even k a level that jumps and
    drifts back, for odd k a tick that rings. Jumps are 1 high."""
    g = np.random.default_rng(1000 + k); at, t, w = [], g.uniform(.1, .2) * FS, FS / g.uniform(8, 30)
    part = g.uniform(.25, .75); x = np.zeros(n)
    while t + w < n - FS // 50: at += [int(t), int(t + part * w)]; t += w
    size = 1 + .08 * g.normal(size=len(at))
    if k % 2:
        q = np.arange(48); f, tau = g.uniform(1000, 5000), g.uniform(1.6, 6.4)
        for a, z in zip(at, size): x[a:a + 48] += z * np.exp(-q / tau) * np.sin(2 * np.pi * f / FS * (q + .5))
    else:
        for i, (a, z) in enumerate(zip(at, size)): x[a:a + 5] += (-1) ** i * z * np.array([.2, .6, .3, -.15, .05])
        x = lfilter([1], [1, -np.exp(-2 * np.pi * g.uniform(5, 40) / FS)], x)
    return x, at

def prepare(split, limit):
    work, cases = ROOT / 'work/cases' / split, []
    noisy = sorted((ROOT / 'data/dns' / split).glob('*_noisy.wav'))
    for f in noisy[:limit]:
        k = f.stem.split('_')[0]
        clean = load(f.with_name(f'{k}_clean.wav')); noise = load(f) - clean
        for cond, (snr, lvl) in NS_CONDS.items():
            s = clean * 10 ** (lvl / 20) / active_rms(clean)
            v = noise * (10 ** ((lvl - snr) / 20) / (np.sqrt((noise ** 2).mean()) + 1e-12))
            g = min(1.0, 0.98 / np.abs(s + v).max())
            for rate in (8000, 16000):
                b = work / f'ns/{cond}/{k}_{rate}'
                near, ref = b.with_suffix('.near.wav'), b.with_suffix('.ref.wav')
                if not ref.exists():
                    save(near, (s + v) * g, rate); save(ref, s * g, rate)
                cases.append(dict(task='ns', cond=cond, rate=rate, clip=k, near=str(near), ref=str(ref)))
    for f in noisy[:limit]:
        k = f.stem.split('_')[0]; clean = load(f.with_name(f'{k}_clean.wav')); noise = load(f) - clean
        clean = clean / active_rms(clean); n = len(clean)
        # hum and handling noise, 15 to 60 Hz, as loud as the speech
        z = np.fft.rfft(np.random.default_rng(int(k)).normal(size=n)); q = np.fft.rfftfreq(n, 1 / FS); z[(q < 15) | (q > 60)] = 0
        z = np.fft.irfft(z, n); z /= np.sqrt((z ** 2).mean())
        for rate in (8000, 16000):
            b = work / f'hpf/rumble/{k}_{rate}'; near = b.with_suffix('.near.wav')
            if not near.exists(): x = (clean + z) * .05; save(near, x * min(1, .98 / np.abs(x).max()), rate)
            cases.append(dict(task='hpf', cond='rumble', rate=rate, clip=k, near=str(near)))
        clean = np.tile(clean, 2); noise = np.tile(noise, 2); noise /= np.sqrt((noise ** 2).mean())
        for cond, lvl in AGC_CONDS.items():
            b = work / f'agc/{cond}/{k}_{FS}'; near, ref = b.with_suffix('.near.wav'), b.with_suffix('.ref.wav')
            if not ref.exists():
                g = np.repeat([10 ** (v / 20) for v in lvl], n)  # a talker 25 dB over a steady room
                save(near, clean * g + noise * 10 ** ((lvl[0] - 25) / 20), FS); save(ref, clean * .05, FS)
            cases.append(dict(task='agc', cond=cond, rate=FS, clip=k, near=str(near), ref=str(ref)))
    for f in noisy[:limit]:
        k = f.stem.split('_')[0]; clean = load(f.with_name(f'{k}_clean.wav')); noise = load(f) - clean
        s = clean * .05 / active_rms(clean); v = noise * (.05 * 10 ** (-25 / 20) / np.sqrt((noise ** 2).mean()))
        z, at = clicks(int(k), len(s))
        for cond, db in CLICK_CONDS.items():
            x = s + v + z * .05 * 10 ** (db / 20); g = min(1.0, .98 / np.abs(x).max())
            for rate in (8000, 16000):
                b = work / f'click/{cond}/{k}_{rate}'; near, ref = b.with_suffix('.near.wav'), b.with_suffix('.ref.wav')
                if not ref.exists(): save(near, x * g, rate); save(ref, s * g, rate)
                cases.append(dict(task='click', cond=cond, rate=rate, clip=k, near=str(near), ref=str(ref), at=at))
    scen = {'farend-singletalk': 'st', 'doubletalk': 'dt', 'nearend-singletalk': 'nst'}
    for name, tag in scen.items():
        for f in sorted((ROOT / 'data/aec' / split).glob(f'{name}_*_mic.wav'))[:limit]:
            k = f.stem.split('_')[1]
            for mode in ('raw', 'aligned'):
                b = work / f'aec/{tag}/{k}_{mode}'
                near, far, played = (b.with_suffix(x) for x in ('.near.wav', '.far.wav', '.played.wav'))
                if not far.exists():
                    mic = load(f); lp = f.with_name(f.name.replace('_mic', '_lpb'))
                    spk = load(lp) if lp.exists() else np.zeros_like(mic)
                    n = min(len(mic), len(spk)); mic, spk = mic[:n], spk[:n]
                    save(played, spk, FS)
                    if mode == 'aligned':
                        # leave 10 ms, so the echo never leads the reference
                        d = max(0, bulk_delay(spk, mic) - FS // 100)
                        spk = np.concatenate([np.zeros(d), spk])[:n]
                    save(near, mic, FS); save(far, spk, FS)
                cases.append(dict(task='aec', cond=f'{tag}-{mode}', tag=tag, rate=FS, clip=k, near=str(near), far=str(far), played=str(played)))
    # Double talk with a known talker: clean speech laid over a real recorded
    # echo, from the middle on, so the canceller has had time to converge.
    talk = sorted((ROOT / 'data/dns' / split).glob('*_clean.wav'))
    echo = sorted((ROOT / 'data/aec' / split).glob('farend-singletalk_*_mic.wav'))
    for i, f in enumerate(echo[:limit]):
        k = f.stem.split('_')[1]
        for ser in (0, 10):
            b = work / f'aec/mix/{k}_{ser}'
            near, far, ref = (b.with_suffix(x) for x in ('.near.wav', '.far.wav', '.ref.wav'))
            if not ref.exists():
                mic, spk = load(f), load(f.with_name(f.name.replace('_mic', '_lpb')))
                n = min(len(mic), len(spk)); mic, spk = mic[:n], spk[:n]; h = n // 2
                t = load(talk[i % len(talk)]); t = np.tile(t, n // len(t) + 1)[:n - h]
                t = np.concatenate([np.zeros(h), t * active_rms(mic[h:]) * 10 ** (ser / 20) / active_rms(t)])
                g = min(1.0, 0.98 / np.abs(mic + t).max())
                save(near, (mic + t) * g, FS); save(far, spk, FS); save(ref, t * g, FS)
            cases.append(dict(task='aec', cond=f'mix-ser{ser}', tag='mix', rate=FS, clip=k, near=str(near), far=str(far), ref=str(ref)))
    # From cold: no time to converge, and people taking turns. Then two clocks
    # that disagree, as when speaker and microphone have a crystal each.
    from fractions import Fraction
    for i, f in enumerate(echo[:limit]):
        k = f.stem.split('_')[1]; b = work / f'aec/start/{k}'
        mic, spk = load(f), load(f.with_name(f.name.replace('_mic', '_lpb')))
        n = min(len(mic), len(spk)); mic, spk = mic[:n], spk[:n]
        t = load(talk[i % len(talk)]); t = t[onset(t):]; t = np.tile(t, 3) / active_rms(t)
        def put(task, cond, near, far, ref=None):
            x = b.with_name(f'{k}_{task}_{cond}'); g = min(1.0, .98 / np.abs(near).max())
            c = dict(task=task, cond=cond, tag=task, rate=FS, clip=k, near=f'{x}.near.wav', far=f'{x}.far.wav')
            if ref is not None: c['ref'] = f'{x}.ref.wav'; save(pathlib.Path(c['ref']), ref * g, FS)
            save(pathlib.Path(c['near']), near * g, FS); save(pathlib.Path(c['far']), far, FS)
            made.append(c)
        done = b.with_name(f'{k}.json')
        if not done.exists():
            # the delay taken out, as in 'aligned', so that only the start or the
            # drift is judged; 'echo-raw' leaves it in
            made = []; o = onset(spk); put('start', 'echo-raw', mic[o:o + 8 * FS], spk[o:o + 8 * FS])
            spk = np.concatenate([np.zeros(max(0, bulk_delay(spk, mic) - FS // 100)), spk])[:n]
            o = onset(spk); m, x = mic[o:o + 8 * FS], spk[o:o + 8 * FS]; lvl = active_rms(m)
            put('start', 'echo', m, x)
            for ser in (0, 10):
                r = t[:len(m)] * lvl * 10 ** (ser / 20); put('start', f'talk-ser{ser}', m + r, x, r)
            # echo for 8 s, the talker alone for 4, then both for 4
            q = 4 * FS; quiet = np.random.default_rng(int(k)).normal(size=q) * 1e-4
            r = np.concatenate([np.zeros(len(m)), t[:2 * q] * lvl])
            put('start', 'turns', np.concatenate([m, quiet, m[q:]])[:len(r)] + r[:len(m) + q + len(m[q:])], np.concatenate([x, np.zeros(q), x[q:]]), r[:len(m) + q + len(m[q:])])
            for ppm in (0, 200, -200):
                # the same echo twice over; in the last third somebody talks, 10 dB above it
                # at most 15 s, so that the drift adds up to 6 ms, within the 10 ms
                # 'aligned' leaves: Rockchip's canceller looks no further than that
                m2, x2 = np.tile(mic[o:o + 15 * FS], 2), np.tile(spk[o:o + 15 * FS], 2)
                if ppm: u = Fraction(1000000 + ppm, 1000000); x2 = resample_poly(x2, u.numerator, u.denominator)
                w = min(len(m2), len(x2)); m2, x2 = m2[:w], x2[:w]; a = w * 2 // 3
                r = np.concatenate([np.zeros(a), np.tile(t, 3)[:w - a] * active_rms(m2[a:]) * 10 ** .5])
                put('drift', f'ppm{ppm:+d}' if ppm else 'ppm0', m2 + r, x2, r)
            done.write_text(json.dumps(made))
        cases += json.loads(done.read_text())
    return cases

AS = {'start': 'aec', 'drift': 'aec', 'click': 'ns'}  # tasks that take another's settings

# --- scores ---
@functools.lru_cache(None)
def session(name):
    import onnxruntime as ort
    o = ort.SessionOptions(); o.intra_op_num_threads = o.inter_op_num_threads = 1
    return ort.InferenceSession(str(ROOT / 'models' / name), o)

def align(x, ref, most=1600):
    """Shift x by the engine's own delay (at most 100 ms) and cut to ref."""
    c = correlate(x, ref, method='fft'); m = len(ref) - 1
    d = int(np.argmax(np.abs(c[m:m + most])))
    y = np.zeros_like(ref); t = x[d:d + len(ref)]; y[:len(t)] = t
    return y, d

def dnsmos(x):
    x = x * (10 ** (-26 / 20) / active_rms(x))
    n = int(9.01 * FS)
    while len(x) < n: x = np.concatenate([x, x])
    r = [session('dnsmos_p835.onnx').run(None, {'input_1': x[i:i + n].astype('f4')[None]})[0][0]
         for i in range(0, len(x) - n + 1, FS)]
    s, b, o = np.mean(r, 0)
    return (float(np.polyval([-0.08397278, 1.22083953, 0.0052439], s)), float(np.polyval([-0.13166888, 1.60915514, -0.39604546], b)),
            float(np.polyval([-0.06766283, 1.11546468, 0.04602535], o)))

def score_ns(c, out):
    from pesq import pesq
    from pystoi import stoi
    ref, x = load(c['ref']), load(out)
    x, d = align(x, ref)
    if (x ** 2).mean() < 1e-12: x = x + 1e-6 * np.random.default_rng(0).normal(size=len(x))
    a = (x @ ref) / (ref @ ref); e = x - a * ref
    r = {'sisdr': 10 * np.log10(a * a * (ref @ ref) / (e @ e + 1e-20)), 'estoi': stoi(ref, x, FS, extended=True), 'delay_ms': d / 16}
    try: r['pesq'] = pesq(8000 if c['rate'] == 8000 else FS, *((resample_poly(v, 1, 2) for v in (ref, x)) if c['rate'] == 8000 else (ref, x)), 'nb' if c['rate'] == 8000 else 'wb')
    except Exception: r['pesq'] = 1.0  # PESQ found no speech left
    r['sig'], r['bak'], r['ovrl'] = dnsmos(x)
    return r

def click_db(ref, near, x, at):
    """How much quieter the clicks in the pauses got, above 300 Hz, against the
    talker. None if there is no talker left to measure against, or no click in
    a pause."""
    a = (x @ ref) / (ref @ ref)
    if not a > 1e-3: return None
    hp = butter(4, 300, 'hp', fs=FS, output='sos'); x, near = sosfilt(hp, x) / a, sosfilt(hp, near)
    e = lambda y, t: (y[t - FS // 500:t + 3 * FS // 500] ** 2).sum() + 1e-12
    quiet = active_rms(ref) * .01; warm = 2 * FS  # an engine may take 2 s to learn them
    q = [10 * np.log10(e(near, t) / e(x, t)) for t in at if t > warm and np.sqrt((ref[t - 320:t + 320] ** 2).mean()) < quiet]
    return float(np.median(q)) if q else None

def score_click(c, out):
    r = score_ns(c, out); ref = load(c['ref'])
    v = click_db(ref, load(c['near']), align(load(out), ref)[0], c['at'])
    return r if v is None else r | {'click_db': v}

def score_hpf(c, out):
    r, a = wavfile.read(c['near']); _, b = wavfile.read(out); q = np.fft.rfftfreq(len(a), 1 / r)
    a, b = (np.abs(np.fft.rfft(v.astype(float))) ** 2 for v in (a, b))
    band = lambda lo, hi: float(10 * np.log10((b[(q >= lo) & (q < hi)].sum() + 1) / (a[(q >= lo) & (q < hi)].sum() + 1)))
    return {'rumble_db': band(20, 80), 'speech_db': band(300, 1000)}

def score_agc(c, out):
    from pystoi import stoi
    ref, near, x = load(c['ref']), load(c['near']), load(out); n = len(ref) // 2
    clip = 100 * float((np.abs(x[n:]) > .9995).mean())
    x, _ = align(x, ref); ref, near, x = ref[n:], near[n:], x[n:]
    e, i, o = ((v[:n // 320 * 320].reshape(-1, 320) ** 2).mean(1) + 1e-12 for v in (ref, near, x))
    talk, rest = e > e.max() * 1e-3, e < e.max() * 1e-5
    db = lambda v: 10 * np.log10(v.mean())
    r = {'level': db(o[talk]), 'clipped': clip, 'estoi': stoi(ref, x, FS, extended=True)}
    # how much closer the room has come to the talker
    if rest.sum() > 10: r['room_db'] = (db(o[rest]) - db(o[talk])) - (db(i[rest]) - db(i[talk]))
    return r

def aecmos(tag, far, mic, enh):
    import librosa
    def mel(x):
        m = librosa.feature.melspectrogram(y=x, sr=FS, n_fft=513, hop_length=256, n_mels=160)
        return ((librosa.power_to_db(m, ref=np.max) + 40) / 40).T
    n = 20 * FS; f = [mel(v[:n]) for v in (far, mic, enh)]
    mark = (0 if tag == 'nst' else 1, 0 if tag == 'st' else 1, 1)
    f = [np.concatenate([v, np.full((20, 160), m), np.zeros((20, 160))]) for v, m in zip(f, mark)]
    s = session('aecmos_16k.onnx')
    r = s.run([], {s.get_inputs()[0].name: np.stack(f)[None].astype('f4'), 'h0': np.zeros((4, 1, 64), 'f4')})[0]
    return float(np.ravel(r)[0]), float(np.ravel(r)[1])

def score_mix(c, out):
    from pystoi import stoi
    ref, x = load(c['ref']), load(out); h = len(ref) // 2
    x, _ = align(x, ref); ref, x = ref[h:], x[h:]
    if (x ** 2).mean() < 1e-12: x = x + 1e-6 * np.random.default_rng(0).normal(size=len(x))
    a = (x @ ref) / (ref @ ref); e = x - a * ref
    return {'sisdr': 10 * np.log10(a * a * (ref @ ref) / (e @ e + 1e-20)), 'estoi': stoi(ref, x, FS, extended=True)}

def talker(ref, x):
    """what is left of a known talker"""
    from pystoi import stoi
    if (x ** 2).mean() < 1e-12: x = x + 1e-6 * np.random.default_rng(0).normal(size=len(x))
    a = (x @ ref) / (ref @ ref); e = x - a * ref
    return {'sisdr': 10 * np.log10(a * a * (ref @ ref) / (e @ e + 1e-20)), 'estoi': stoi(ref, x, FS, extended=True), 'kept': 20 * np.log10(abs(a) + 1e-3)}

def gone(mic, x): return 10 * np.log10(((mic ** 2).mean() + 1e-12) / ((x ** 2).mean() + 1e-12))

def score_start(c, out):
    mic, x = load(c['near']), load(out); x = np.concatenate([x, np.zeros(max(0, len(mic) - len(x)))])
    if c['cond'].startswith('echo'): return {f'erle_{b}': gone(mic[a * FS:b * FS], x[a * FS:b * FS]) for a, b in ((0, 2), (2, 4), (4, 8))}
    ref = load(c['ref']); x, _ = align(x, ref)
    return talker(ref[-4 * FS:], x[-4 * FS:]) if c['cond'] == 'turns' else talker(ref[:4 * FS], x[:4 * FS])

def score_drift(c, out):
    mic, ref, x = load(c['near']), load(c['ref']), load(out); a = len(mic) // 3
    r = {'erle': gone(mic[a:2 * a - FS], x[a:2 * a - FS])}
    x, _ = align(x, ref); return r | talker(ref[2 * a:], x[2 * a:])

def score_aec(c, out):
    if c['tag'] == 'mix': return score_mix(c, out)
    # always against what was played, whatever alignment the engine was given
    far, mic, x = load(c['played']), load(c['near']), load(out)
    # the part the challenge rates, after the time given to converge
    n = len(mic)
    i = {'st': n // 2, 'dt': n - int((n / FS - 15) / 2 * FS) if n > 17 * FS else n // 2, 'nst': 0}[c['tag']]
    far, mic, y = far[i:], mic[i:], x[i:]
    e, d = aecmos(c['tag'], far, mic, y)
    r = {'echo_mos': e, 'deg_mos': d}
    if c['tag'] == 'st': r['erle'] = 10 * np.log10((mic ** 2).mean() / ((y ** 2).mean() + 1e-12))
    return r

@functools.lru_cache(None)
def digest(p):
    return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()

def job(a):
    """Run and score one case. The score is kept under a key made of
    everything it depends on: the engine's files and settings, the input
    files, and this script."""
    name, eng, c = a
    sub = dict(root=str(ROOT), build=os.environ.get('OVQ_BUILD', str(ROOT / 'build')), python=sys.executable)
    words = [w.format(**sub) for w in eng['cmd']]
    files = [w for w in words + [c[k] for k in ('near', 'far', 'ref', 'played') if k in c] if os.path.isfile(w)]
    cid = hashlib.sha256(json.dumps([name, words, eng[AS.get(c['task'], c['task'])], c, [digest(f) for f in files + [__file__]]]).encode()).hexdigest()[:24]
    kept = ROOT / 'work/scores' / f'{cid}.json'
    if kept.exists(): return json.loads(kept.read_text())
    r = run_case(name, eng, words, c, cid)
    kept.parent.mkdir(parents=True, exist_ok=True)
    tmp = kept.with_suffix(f'.{os.getpid()}'); tmp.write_text(json.dumps(r)); tmp.replace(kept)
    return r

def run_case(name, eng, words, c, cid):
    split = pathlib.Path(c['near']).relative_to(ROOT / 'work/cases').parts[0]  # clip numbers repeat between splits
    d = ROOT / 'work/out' / split / name / c['task'] / c['cond']; d.mkdir(parents=True, exist_ok=True)
    out, st = d / f"{c['clip']}_{c['rate']}_{cid}.wav", d / f'{cid}.stats'
    cmd = words + ['--near', c['near'], '--out', str(out), '--stats', str(st)]
    if 'far' in c: cmd += ['--far', c['far']]
    for k in eng[AS.get(c['task'], c['task'])]: cmd += ['--set', k]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
    base = {k: c[k] for k in ('task', 'cond', 'rate', 'clip')} | {'engine': name}
    if p.returncode == 3: return base | {'unsupported': True}
    if p.returncode: raise RuntimeError(f'{name} {cmd}: {p.returncode}\n{p.stderr[-400:]}')
    return base | {'ns': score_ns, 'click': score_click, 'aec': score_aec, 'hpf': score_hpf, 'agc': score_agc, 'start': score_start, 'drift': score_drift}[c['task']](c, out)

def ci(v, n=2000):
    v = np.asarray(v); g = np.random.default_rng(0)
    m = v[g.integers(0, len(v), (n, len(v)))].mean(1)
    return float(v.mean()), float(np.percentile(m, 2.5)), float(np.percentile(m, 97.5))

METRICS = {'click': ('click_db', 'ovrl', 'sig', 'bak', 'pesq', 'estoi', 'sisdr'), 'start': ('erle_2', 'erle_4', 'erle_8', 'estoi', 'sisdr', 'kept'), 'drift': ('erle', 'estoi', 'sisdr', 'kept'),
           'ns': ('ovrl', 'sig', 'bak', 'pesq', 'estoi', 'sisdr', 'delay_ms'), 'aec': ('echo_mos', 'deg_mos', 'erle', 'sisdr', 'estoi'),
           'hpf': ('rumble_db', 'speech_db'), 'agc': ('level', 'clipped', 'room_db', 'estoi')}
def report(rows):
    out = []
    keys = sorted({(r['task'], r['cond'], r['rate']) for r in rows}, key=lambda k: (k[0] != 'ns', k[2], list(NS_CONDS).index(k[1]) if k[1] in NS_CONDS else 9, k[1]))
    for t, cond, rate in keys:
        sel = [r for r in rows if (r['task'], r['cond'], r['rate']) == (t, cond, rate) and not r.get('unsupported')]
        ms = [m for m in METRICS[t] if any(m in r for r in sel)]
        out += [f'\n#### {t} {cond}, {rate // 1000} kHz\n', '| engine | ' + ' | '.join(ms) + ' |', '|---' * (len(ms) + 1) + '|']
        for e in dict.fromkeys(r['engine'] for r in sel):
            q = [r for r in sel if r['engine'] == e]
            cells = []
            for m in ms:
                a, lo, hi = ci([r[m] for r in q if m in r] or [np.nan]); cells.append(f'{a:.2f} ±{(hi - lo) / 2:.2f}')
            out.append(f'| {e} | ' + ' | '.join(cells) + ' |')
    return '\n'.join(out)

def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--split', default='test'); p.add_argument('--engines'); p.add_argument('--registry', action='append', default=[])
    p.add_argument('--limit', type=int); p.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) - 2))
    p.add_argument('--task'); p.add_argument('--out', default=str(ROOT / 'work/results.json'))
    a = p.parse_args()
    eng = {}
    for f in [ROOT / 'bench/engines.json', *a.registry]: eng |= json.load(open(f))
    if a.engines: eng = {k: eng[k] for k in a.engines.split(',')}
    cases = [c for c in prepare(a.split, a.limit) if a.task is None or c['task'] in a.task.split(',')]
    jobs = [(n, e, c) for n, e in eng.items() for c in cases if AS.get(c['task'], c['task']) in e]
    with cf.ProcessPoolExecutor(a.jobs) as ex:
        rows = list(ex.map(job, jobs, chunksize=4))
    json.dump(rows, open(a.out, 'w'), indent=0)
    print(report(rows))

if __name__ == '__main__': main()
