#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""gtcrn_weights.py gtcrn_simple.onnx > engines/gtcrn_weights.h: the published
weights in the order engines/gtcrn_net.h reads them, matrices in 16 bits, batch
norms folded in, the filterbank without its zeros. See docs/gtcrn.md."""
import pathlib, sys, numpy as np, onnx
from onnx import numpy_helper as nh
g = onnx.load(sys.argv[1]).graph
I = {i.name: nh.to_array(i) for i in g.initializer}
for n in g.node:
    if n.op_type == 'Constant': I[n.output[0]] = nh.to_array(n.attribute[0].t)
out = []
def put(name, a):
    a = np.asarray(a, 'f4').ravel(); out.append((name, len(a)))
    print(f'static const float {name}[{len(a)}] __attribute__((aligned(16))) = {{' + ','.join(f'{x:.9g}f' if '.' in f'{x:.9g}' or 'e' in f'{x:.9g}' else f'{x:.0f}.f' for x in a) + '};')
def ints(name, q):
    print(f'static const int16_t {name}[{q.size}] __attribute__((aligned(16))) = {{' + ','.join(str(int(x)) for x in q.ravel()) + '};')
def quant(name, a, n):
    """16-bit weights with n outputs in the last axis, and what one step of each
    output is worth. No sum of products with 16-bit inputs can overflow."""
    w = np.asarray(a, 'f8').reshape(-1, n); step = np.maximum(np.maximum(abs(w).max(0) / 32767, abs(w).sum(0) / 65000), 1e-12)
    q = np.round(w / step).astype(int); assert abs(q).max() < 32768 and (abs(q).sum(0) * 32768 < 2 ** 31).all()
    ints(name, q); put(name + '_s', step)
nodes = [n for n in g.node if n.op_type in ('Conv', 'ConvTranspose', 'GRU', 'MatMul', 'PRelu', 'BatchNormalization', 'Mul', 'Add') and (n.op_type != 'Mul' or any(x in I for x in n.input)) and (n.op_type != 'Add' or any(x in I for x in n.input))]
at = 0
def take(op):
    global at
    while nodes[at].op_type != op: at += 1
    n = nodes[at]; at += 1
    return n, [I[x] for x in n.input if x in I]
def conv(tr):
    """weights as [kernel..., in, out], bias; a batch norm behind is folded in"""
    n, w = take('ConvTranspose' if tr else 'Conv'); a = {x.name: x for x in n.attribute}; G = a['group'].i
    W, b = w[0], w[1]
    if tr: W = np.concatenate([x.transpose(1, 0, 2, 3)[None] for x in np.split(W, G)])[:, :, :, ::-1, ::-1]  # [g, out, in, kt, kf], gathered not scattered
    else: W = np.stack(np.split(W, G))
    if tr:
        m, (s, o, mu, v) = take('BatchNormalization'); e = [x.f for x in m.attribute if x.name == 'epsilon'][0]
        k = s / np.sqrt(v + e); W = W * k.reshape(G, -1, 1, 1, 1); b = (b - mu) * k + o
    return W, b
def prelu(): return take('PRelu')[1][0].ravel()
def gru(name):
    n, w = take('GRU'); W, R, B = w[:3]
    for d in range(W.shape[0]):
        H = R.shape[2]; s = f'{name}{"fb"[d]}' if W.shape[0] > 1 else name
        quant(s + '_w', W[d].T, 3 * H); quant(s + '_r', R[d].T, 3 * H); put(s + '_b', np.concatenate([B[d][:2 * H] + B[d][3 * H:5 * H], B[d][2 * H:3 * H], B[d][5 * H:]]))
def linear(name):
    (_, w), (_, b) = take('MatMul'), take('Add'); quant(name + '_w', w[0], w[0].shape[1]); put(name + '_b', b[0])
def block(name, tr):
    W, b = conv(tr); W = W[0, :, :, 0, 0]  # out, in = channel * 3 + position
    quant(name + '_p1w', W.reshape(16, 8, 3).transpose(2, 1, 0), 16); put(name + '_p1b', b); put(name + '_a1', prelu())
    W, b = conv(tr); quant(name + '_dw', W[:, 0, 0].transpose(1, 2, 0), 16); put(name + '_db', b); put(name + '_a2', prelu())  # [time, bin, channel]
    W, b = conv(tr); quant(name + '_p2w', W[0, :, :, 0, 0].T, 8); put(name + '_p2b', b)
    gru(name + '_g'); linear(name + '_f')
print('/* Made by scripts/gtcrn_weights.py from GTCRN, which is')
for l in (pathlib.Path(sys.argv[1]).parents[2] / 'LICENSE').read_text().strip().split('\n'): print((' * ' + l).rstrip())
print(' */')
def bank(name, W):  # [from, to]: for every one of the 192 bins, up to two bands
    t = W if W.shape[0] == 192 else W.T; band = np.array([np.flatnonzero(r)[0] if r.any() else 0 for r in t]); band = np.minimum(band, 62)
    w = np.stack([t[i, [b, b + 1]] for i, b in enumerate(band)]); assert (t != 0).sum() == (w != 0).sum()
    print(f'static const unsigned char {name}_at[192] = {{' + ','.join(map(str, band)) + '};'); put(name + '_w', w)
_, w = take('MatMul'); bank('erb', w[0])
W, b = conv(False); W = W[0, :, :, 0].reshape(16, 3, 3, 5)  # out, channel, position, tap
w7 = np.zeros((3, 7, 4, 16))  # [first|inner|last, tap, channel, out]: features and convolution in one
for e in range(3):
    for p in range(3):
        for t in range(5):
            if (e == 0 and t < 2) or (e == 2 and t > 2): continue
            w7[e, p + t, :3] += W[:, :, p, t].T
quant('c0_w', w7, 16); put('c0_b', b); put('c0_a', prelu())
W, b = conv(False); quant('c1_w', W[:, :, :, 0].transpose(3, 2, 0, 1), 16); put('c1_b', b); put('c1_a', prelu())  # [tap, in, group, out]
for i in range(3): block(f'e{i}', False)
for i in range(2):
    d = f'r{i}'
    gru(d + '_a1'); gru(d + '_a2'); linear(d + '_af')
    for k in ('w', 'b'):
        while True:
            _, w = take('Mul' if k == 'w' else 'Add')
            if w[0].shape == (33, 16): break
        put(d + '_an' + k, w[0])
    gru(d + '_b1'); gru(d + '_b2'); linear(d + '_bf')
    for k in ('w', 'b'):
        while True:
            _, w = take('Mul' if k == 'w' else 'Add')
            if w[0].shape == (33, 16): break
        put(d + '_bn' + k, w[0])
for i in range(3): block(f'd{i}', True)
W, b = conv(True); quant('c3_w', W[:, :, :, 0, ::-1].transpose(3, 2, 0, 1), 16); put('c3_b', b); put('c3_a', prelu())
W, b = conv(True); t = W[0, :, :, 0, ::-1]; st = np.maximum(abs(t).max((1, 2)) / 32767, abs(t).sum((1, 2)) / 65000); ints('c4_w', np.round(t / st[:, None, None]).transpose(2, 0, 1)); put('c4_w_s', st); put('c4_b', b)  # [tap, out, in]
_, w = take('MatMul'); bank('inv', w[0])
