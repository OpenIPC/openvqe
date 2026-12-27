# Method

## Noise reduction

Speech and noise come from the DNS Challenge test set, separated (noise is
noisy minus clean) and mixed again: SNR −5, 5 and 15 dB with speech at
−26 dBFS, and `quiet`, 5 dB with speech at −46 dBFS, as from a talker far from
the camera. Each at 8 and 16 kHz, with gain control off.

| Score | Range | What it says |
|---|---|---|
| `ovrl`, `sig`, `bak` | 1–5 | DNSMOS P.835: a network's guess at how people rate the whole, the speech, the background |
| `pesq` | 1–4.6 | difference from the clean speech (wide band at 16 kHz, narrow at 8) |
| `estoi` | 0–1 | intelligibility |
| `sisdr` | dB | waveform error against the clean speech |
| `delay_ms` | ms | the engine's own delay, removed before scoring |

DNSMOS judges level too, so its input is brought to one speech level first.

## Echo cancellation

Real recordings from the AEC Challenge, 16 kHz, noise reduction off:
`st` only the far end talks, `dt` both, `nst` only the near end. `raw` is the
recording as made. In `aligned` the bulk delay is taken out of the reference,
as a camera that knows its own playback delay can do.

`echo_mos` and `deg_mos` are AECMOS (residual echo; other damage), over the
part of the clip the challenge rates. `erle` is how much quieter the echo got.

**`deg_mos` cannot be read alone.** Our check found it rates a *muted* double
talk (4.89) above the untouched recording (3.88). So `mix-ser0` and `mix-ser10`
lay clean speech over a real recorded echo, 0 and 10 dB above it. The talker
is known there, and `estoi` and `sisdr` fall when an engine deletes them.

## Reading the tables

± is half the 95% bootstrap interval of the mean over clips. All engines hear
the same clips, so small differences can be real inside overlapping intervals;
compare per clip (`work/results.json`) before calling one better.

Engines run at their defaults unless the table of engines in
[results.md](results.md) says otherwise. `tune` and `dev` clips are for setting them up; `test`
clips are only for reporting.

`bench/check_metrics.py` damages clips in known ways (muted, clipped, dropped
frames, more noise) and fails if the scores rank them wrongly.

DNSMOS and AECMOS are trained on people's ratings of other systems, mostly on
headset and laptop audio. They are guides, not listeners.
