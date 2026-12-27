# First results, December 2026

Held-out clips: 32 for noise reduction, 40 for echo, plus 32 cases of clean
speech over a real echo. [method.md](method.md) explains the scores.

**Noise reduction: no vendor engine is clearly ahead of plain SpeexDSP. The
neural open engines sound clearly better and cost far too much as they stand.**

**Echo cancellation: WebRTC's AEC at its mildest setting removes about as much
echo as the best vendor engines, SigmaStar's and Novatek's, and leaves less of
it audible. It harms the talker slightly more (ESTOI 0.02 to 0.04 lower), and
takes about twice SigmaStar's CPU (timed at its default setting).**

## Noise reduction, 16 kHz

DNSMOS overall / ESTOI. Higher is better.

| Engine | −5 dB | 5 dB | 15 dB | quiet talker | CPU, Cortex-A7 | CPU, MIPS XBurst |
|---|---|---|---|---|---|---|
| untouched | 1.50 / 0.47 | 2.20 / 0.72 | 2.81 / 0.89 | 2.20 / 0.72 | | |
| HiSilicon `libhive_ANR` | 1.67 / 0.47 | 2.41 / 0.72 | 2.90 / 0.89 | 2.36 / 0.72 | **1.7 %** | |
| Goke `libvqe_talkv2`, one stage ¹ | 1.66 / 0.44 | 2.42 / 0.67 | 2.87 / 0.83 | 2.40 / 0.67 | 6.8 % | |
| XM `libxmaudio3a` | 1.68 / 0.46 | 2.47 / 0.70 | 2.83 / 0.86 | 2.46 / 0.70 | | |
| Axera `libax_audio_3a` | 1.71 / 0.46 | 2.41 / 0.70 | 2.84 / 0.86 | 2.41 / 0.70 | | |
| Rockchip `RKAP_ANR` | 1.73 / 0.45 | 2.48 / 0.69 | 2.95 / 0.86 | 2.48 / 0.68 | table below | |
| SigmaStar `libAPC` | 1.61 / 0.48 | 2.51 / 0.72 | 2.95 / 0.89 | 2.51 / 0.72 | table below | |
| Novatek `audlib_anr` | 1.68 / 0.47 | 2.47 / 0.71 | 2.89 / 0.88 | 2.44 / 0.68 | table below | |
| SpeexDSP, fixed point | 1.58 / 0.48 | 2.46 / 0.73 | 2.89 / 0.89 | 2.46 / 0.71 | 1.9 % | 2.5 % |
| WebRTC NS, fixed point | 1.68 / 0.46 | 2.47 / 0.70 | 2.83 / 0.86 | 2.46 / 0.70 | 2.2 % | 3.0 % |
| RNNoise 0.1.1 | 2.08 / 0.49 | 2.65 / 0.76 | 3.04 / 0.92 | 2.61 / 0.77 | 28 % | 38 % |
| GTCRN | **2.39 / 0.60** | **2.90 / 0.82** | **3.21 / 0.92** | **2.76 / 0.79** | 96 % ² | |

¹ The only one of its stages we could confirm we were driving. Its others may
do better. Timed on a GK7205V510, not the same chip as the rest of the column.
² Generated C with no optimisation: an upper bound.

## Echo cancellation, 16 kHz

Reference delay removed, except `raw`. ERLE is echo removed; ESTOI is how much
of the near-end talker survives, with the echo as loud as they are (untouched:
0.60).

| Engine | ERLE raw | ERLE aligned | Talker ESTOI | CPU, Cortex-A7 | CPU, MIPS XBurst |
|---|---|---|---|---|---|
| HiSilicon `libhive_AEC` | 2.9 dB | 7.6 dB | 0.61 | 7.5 % | |
| XM (AECM) | 15.0 dB | 15.1 dB | 0.38 | | |
| Axera (AECM) | 16.1 dB | 15.3 dB | 0.40 | | |
| SigmaStar `libAEC` | 6.9 dB | 16.5 dB | 0.63 | table below | |
| Novatek `audlib_aec` ⁴ | 4.7 dB | 11.4 dB | 0.64 | table below | |
| the same, leakage estimate off ⁴ | 6.5 dB | 17.4 dB | 0.62 | | |
| Rockchip `RKAP_3A` ⁴ | 1.0 dB | 25.5 dB | 0.56 | table below | |
| WebRTC AEC, mildest setting | 6.7 dB | 14.0 dB | 0.59 | 10 % | 16 % ³ |
| WebRTC AECM | 15.0 dB | 15.1 dB | 0.38 | 3.4 % | 4.2 % |
| SpeexDSP, float | 4.3 dB | 6.0 dB | **0.67** | 8.3 % | 13 % |
| SpeexDSP, fixed point | 3.2 dB | 3.9 dB | 0.64 | 8.6 % | 10 % |

³ Timed at the default setting.
⁴ With its own noise reduction on, which flatters the echo removed.

XM's scores match our own build of WebRTC's code almost to the digit.

## CPU on the vendors' own chips, 16 kHz

The chips differ in speed, so compare within a column.

| Engine | Rockchip RV1109 | SigmaStar SSC33x | Novatek NT98566 |
|---|---|---|---|
| **vendor noise reduction** | 0.9 % | 2.8 % | 3.2 % |
| SpeexDSP, fixed point | 1.2 % | 2.1 % | 2.2 % |
| WebRTC NS, fixed point | 1.4 % | 2.5 % | 2.4 % |
| RNNoise 0.1.1 | 17 % | 32 % | 26 % |
| **vendor echo cancellation** | 7.4 % ⁴ | 6.2 % | 9.5 % ⁴ |
| SpeexDSP, fixed point | 5.1 % | 9.6 % | 8.2 % |
| WebRTC AECM | 2.0 % | 3.8 % | 3.1 % |
| WebRTC AEC, default setting | 6.2 % | 12 % | 8.8 % |

Novatek's noise reducer delays the sound by 96 ms; SigmaStar's by 12 ms.

## What this does not show

- Anyka, Ingenic and Fullhan engines are not measured.
- Settings were chosen on separate tuning clips; most engines kept their
  defaults. Changed: WebRTC AEC, SigmaStar noise reduction (fast adaptation),
  Novatek (noise strength 25; echo filter of 1024 taps, as its default
  removed almost nothing).
- With 16 clips per echo condition, Rockchip's lead in aligned echo removed
  over SigmaStar is within the error, and so are the differences of
  WebRTC AEC and of Novatek with its leakage estimate off.
- Automatic scores only: nobody has listened to these clips for a rating.
- No clip was recorded with a camera's own microphone.
- CPU is process time at 16 kHz: three runs of 30 s on a Hi3516EV300 and of
  10 s on the vendors' chips, two of 10 s on a T23N. A Hi3516AV300 was within 5 % of the first.
