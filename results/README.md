# Results data

| File | What | Written by |
|---|---|---|
| `scores.csv` | every score of every clip, held-out set | `bench/report.py --add` |
| `cpu.csv` | every timing pass on every chip, with memory and clock | `bench/cpu.py` |
| `size.csv` | code and compressed size | `bench/size.py` |
| `wer.csv` | words a recogniser got wrong, clip by clip | `bench/wer.py` |
| `engines.json` | labels, library hashes and settings | by hand |

`bench/report.py` turns them into the tables of [docs/results.md](../docs/results.md).
