#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Fetch the scoring models (DNSMOS P.835, AECMOS) into models/."""
import hashlib, pathlib, urllib.request
M = pathlib.Path(__file__).resolve().parent.parent / 'models'
FILES = {
    'dnsmos_p835.onnx': ('microsoft/DNS-Challenge', '785ab12275d5cf9341c5e946b0eee9f8825ece3b', 'DNSMOS/DNSMOS/sig_bak_ovr.onnx', '269fbebdb513aa23cddfbb593542ecc540284a91849ac50516870e1ac78f6edd'),
    'aecmos_16k.onnx': ('microsoft/AEC-Challenge', '8f861f0f8ffca26a3d1d16f17f2594ea89abe7ac', 'AECMOS/AECMOS_local/Run_1663915512_Stage_0.onnx', 'f53122f43cb7e5b77ec797e85c8b997cfc2aac8220857c709226d876de8c0a99'),
}
M.mkdir(exist_ok=True)
for name, (repo, commit, path, sha) in FILES.items():
    out = M / name
    if out.exists() and hashlib.sha256(out.read_bytes()).hexdigest() == sha:
        continue
    blob = urllib.request.urlopen(f'https://raw.githubusercontent.com/{repo}/{commit}/{path}').read()
    if hashlib.sha256(blob).hexdigest() != sha:
        raise SystemExit(f'{name}: wrong SHA-256')
    out.write_bytes(blob)
    print('fetched', name)
