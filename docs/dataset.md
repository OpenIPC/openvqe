# Dataset

`bench/dataset.tsv` pins 324 files by commit and SHA-256. Nothing is re-hosted;
`fetch_data.py` takes them from the Microsoft repositories below.

| Set | Clips | Source |
|---|---|---|
| Noise reduction | 16 tune, 24 dev, 32 test (noisy and clean) | [DNS-Challenge](https://github.com/microsoft/DNS-Challenge), synthetic test set without reverberation |
| Echo | 14 tune, 36 dev, 40 test (microphone and loopback) | [AEC-Challenge](https://github.com/microsoft/AEC-Challenge) |

The repositories publish the data under CC BY 4.0 and the code and models
(DNSMOS, AECMOS) under MIT. The DNS clips are built from other collections with
their own terms, listed in that repository's README. `pesq` and `pystoi` are
MIT-licensed Python packages; PESQ itself is ITU-T P.862.

`dev` was drawn at random with a fixed seed from what `tune` and `test` leave;
`bench/pick_dev.py` draws it again and checks the list.
