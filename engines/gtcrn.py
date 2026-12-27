#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""GTCRN (48 K parameters) as a plug-in, streaming through ONNX Runtime.

16 kHz only; 8 kHz input is resampled up and back. For quality scores: the CPU
figure is ONNX Runtime's on this host, not a camera's."""
import argparse, json, pathlib, sys, time
import numpy as np, onnxruntime
from scipy.io import wavfile
from scipy.signal import resample_poly

p = argparse.ArgumentParser()
for a in ('--near', '--out'): p.add_argument(a, required=True)
p.add_argument('--far'); p.add_argument('--stats'); p.add_argument('--set', action='append')
a = p.parse_args()
rate, x = wavfile.read(a.near)
if rate not in (8000, 16000): sys.exit(3)
n = len(x)
x = x.astype(np.float32) / 32768
if rate == 8000: x = resample_poly(x, 2, 1).astype(np.float32)
so = onnxruntime.SessionOptions(); so.intra_op_num_threads = so.inter_op_num_threads = 1
s = onnxruntime.InferenceSession(str(pathlib.Path(__file__).parent.parent / 'deps/gtcrn/stream/onnx_models/gtcrn_simple.onnx'), so)
win = np.sqrt(np.hanning(513)[:512]).astype(np.float32)
c = {'conv_cache': np.zeros((2, 1, 16, 16, 33), 'f4'), 'tra_cache': np.zeros((2, 3, 1, 1, 16), 'f4'), 'inter_cache': np.zeros((2, 1, 33, 16), 'f4')}
buf = np.concatenate([np.zeros(256, 'f4'), x, np.zeros(512, 'f4')]); out = np.zeros_like(buf)
t = time.process_time()
for i in range(0, len(buf) - 512 + 1, 256):
    f = np.fft.rfft(buf[i:i + 512] * win)
    y, c['conv_cache'], c['tra_cache'], c['inter_cache'] = s.run([], {'mix': np.stack([f.real, f.imag], -1).astype('f4')[None, :, None], **c})
    out[i:i + 512] += np.fft.irfft(y[0, :, 0, 0] + 1j * y[0, :, 0, 1], 512) * win
cpu = time.process_time() - t
# left as it streams: a sample is final one hop after it came in
y = out[:len(x)]
if rate == 8000: y = resample_poly(y, 1, 2)
wavfile.write(a.out, rate, np.clip(y[:n] * 32768, -32768, 32767).astype(np.int16))
if a.stats: json.dump({'engine': 'gtcrn', 'rate': rate, 'frame': 256, 'seconds': n / rate, 'cpu_s': cpu, 'cpu_pct': 100 * cpu * rate / n}, open(a.stats, 'w'))
