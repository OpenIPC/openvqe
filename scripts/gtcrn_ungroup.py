#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""gtcrn_ungroup.py in.onnx out.onnx: grouped ConvTranspose, which onnx2c
does not take, rewritten as one per group. See docs/gtcrn.md."""
import sys
import numpy as np, onnx
from onnx import helper as h, numpy_helper as nh
m=onnx.load(sys.argv[1]);g=m.graph
w={i.name:nh.to_array(i) for i in g.initializer}; out=[]
for n in g.node:
    a={x.name:h.get_attribute_value(x) for x in n.attribute}
    if n.op_type!='ConvTranspose' or a.get('group',1)==1: out.append(n);continue
    k=a.pop('group'); W=w[n.input[0+1]]; c=W.shape[0]//k; p=n.output[0].replace('.','_')
    for i in range(k):
        for t,v in (('b',i*c),('e',(i+1)*c),('a',1)): g.initializer.append(nh.from_array(np.array([v],'i8'),f'{p}_{t}x{i}'))
        out.append(h.make_node('Slice',[n.input[0],f'{p}_bx{i}',f'{p}_ex{i}',f'{p}_ax{i}'],[f'{p}_s{i}']))
        g.initializer.append(nh.from_array(W[i*c:(i+1)*c].copy(),f'{p}_w{i}')); ins=[f'{p}_s{i}',f'{p}_w{i}']
        if len(n.input)>2:
            b=w[n.input[2]]; q=len(b)//k; g.initializer.append(nh.from_array(b[i*q:(i+1)*q].copy(),f'{p}_b{i}')); ins.append(f'{p}_b{i}')
        out.append(h.make_node('ConvTranspose',ins,[f'{p}_o{i}'],**a))
    out.append(h.make_node('Concat',[f'{p}_o{i}' for i in range(k)],[n.output[0]],axis=1))
del g.node[:]; g.node.extend(out); m=onnx.shape_inference.infer_shapes(m); onnx.checker.check_model(m); onnx.save(m,sys.argv[2])
