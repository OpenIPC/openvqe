# Results

Every table here is written by `bench/report.py` from the files in `results/`,
clip by clip scores included. `scripts/reproduce.sh` gets the open engines'
scores again from a clean clone. [spec.md](spec.md) says what the engine has
to reach, [method.md](method.md) what the scores mean.

- **Echo: OpenVQE beats HiSilicon's engine on echo removed, echo rating and
  talker clarity, whether or not the echo's delay is known.** With an unknown
  delay it removes more than any engine that keeps the talker intelligible.
  AECM, XM and Axera remove as much, and the talker with it.
- **It is not the best at everything.** With the delay known, Rockchip removes
  11 dB more on average (just inside the error of 16 clips), and WebRTC AEC has a slightly better echo rating. SigmaStar and
  Rockchip rate better for other damage when both ends talk (`deg_mos`).
- **Noise: OpenVQE keeps talkers a little clearer than HiSilicon's engine at
  every level** (0.005 to 0.013 of ESTOI, small but beyond the error), with a
  DNSMOS as good or better, for 1.1 instead of 1.8 % of the same core. No vendor
  is clearly ahead of plain SpeexDSP. The two neural
  engines score far higher. RNNoise needs 17 to 32 % of a core, **GTCRN, written
  by hand in 16 bits, 6 to 11 %**, with the better scores of the two.
- **Gain: OpenVQE brings near and distant talkers to one level, as far as its
  24 dB reach, and brings the room up less than HiSilicon's or
  SpeexDSP's.** SpeexDSP holds the
  level as well, HiSilicon's to 0.6 dB. WebRTC's takes a quarter of the CPU, but
  leaves a distant talker 5 to 14 dB quieter than a near one. In the seconds
  after a shout OpenVQE is still 3 dB too loud.
- **Without floating point: the fixed-point build scores the same** and gives
  the same samples on every processor. It costs more than SpeexDSP's:
  15.6 against 12.1 % for echo, 3.8 against 3.3 % for noise.
- **No engine tested helped a speech recogniser.** It made the fewest mistakes
  on untouched sound.

## Noise reduction, 16 kHz

DNSMOS overall / ESTOI on 32 held-out clips. Higher is better.

<!-- noise -->
| Engine | −5 dB | 5 dB | 15 dB | quiet talker |
|---|---|---|---|---|
| untouched | 1.50 / 0.47 | 2.20 / 0.72 | 2.81 / 0.89 | 2.20 / 0.72 |
| **OpenVQE** | 1.70 / 0.48 | 2.54 / 0.73 | 2.92 / 0.90 | 2.54 / 0.73 |
| **OpenVQE**, fixed point | 1.70 / 0.48 | 2.54 / 0.73 | 2.92 / 0.90 | 2.54 / 0.73 |
| SpeexDSP, fixed point | 1.58 / 0.48 | 2.46 / 0.73 | 2.89 / 0.89 | 2.46 / 0.71 |
| SpeexDSP, float | 1.58 / 0.49 | 2.47 / 0.73 | 2.89 / 0.89 | 2.46 / 0.71 |
| WebRTC NS, fixed point | 1.68 / 0.46 | 2.47 / 0.70 | 2.83 / 0.86 | 2.46 / 0.70 |
| WebRTC NS, float | 1.67 / 0.46 | 2.46 / 0.70 | 2.82 / 0.86 | 2.45 / 0.70 |
| RNNoise 0.1.1 | 2.08 / 0.49 | 2.65 / 0.76 | 3.04 / 0.92 | 2.61 / 0.77 |
| GTCRN | 2.39 / 0.60 | 2.90 / 0.82 | 3.21 / 0.92 | 2.76 / 0.79 |
| GTCRN, 16-bit C | 2.39 / 0.60 | 2.90 / 0.82 | 3.22 / 0.92 | 2.76 / 0.79 |
| HiSilicon | 1.67 / 0.47 | 2.41 / 0.72 | 2.90 / 0.89 | 2.36 / 0.72 |
| Goke, one stage ¹ | 1.66 / 0.44 | 2.42 / 0.67 | 2.87 / 0.83 | 2.40 / 0.67 |
| XM | 1.68 / 0.46 | 2.47 / 0.70 | 2.83 / 0.86 | 2.46 / 0.70 |
| Axera | 1.71 / 0.46 | 2.41 / 0.70 | 2.84 / 0.86 | 2.41 / 0.70 |
| Rockchip ANR | 1.73 / 0.45 | 2.48 / 0.69 | 2.95 / 0.86 | 2.48 / 0.68 |
| Rockchip 3A ² | 1.68 / 0.42 | 2.45 / 0.64 | 2.82 / 0.79 | 2.39 / 0.60 |
| SigmaStar | 1.61 / 0.48 | 2.51 / 0.72 | 2.95 / 0.89 | 2.51 / 0.72 |
| Novatek ² | 1.68 / 0.47 | 2.47 / 0.71 | 2.89 / 0.88 | 2.44 / 0.68 |
<!-- /noise -->

¹ The only one of its stages we could confirm we were driving.

Words a recogniser (faster-whisper large-v3-turbo) gets wrong, against what it
hears in the clean clips; 880 words in 32 clips. In brackets, the 95 % interval
of the difference from untouched sound:

<!-- words -->
| Engine | 5 dB | −5 dB |
|---|---|---|
| untouched | 3.3 % | 20.9 % |
| **OpenVQE** | 6.0 % (-0.6 to +8.2) | 28.3 % (+2.9 to +12.8) |
| SpeexDSP, fixed point | 4.1 % (-0.5 to +2.4) | 24.4 % (+0.7 to +6.2) |
| WebRTC NS, fixed point | 3.4 % (-1.2 to +1.5) | 23.1 % (-1.0 to +5.2) |
| RNNoise 0.1.1 | 5.7 % (+0.4 to +4.5) | 42.5 % (+15.9 to +27.6) |
| GTCRN | 6.0 % (+0.5 to +5.4) | 31.2 % (+5.8 to +15.6) |
| HiSilicon | 4.4 % (+0.0 to +2.4) | 28.6 % (+3.9 to +13.2) |
| Goke, one stage ¹ | 4.5 % (-0.2 to +2.8) | 26.8 % (+2.9 to +9.0) |
<!-- /words -->

## Echo cancellation, 16 kHz

16 far-end clips and 16 clips of a known talker over a real echo, held out.
`raw` is the recording as made; in `aligned` the echo's delay is taken out of
the reference. The echo rating is AECMOS, 1 to 5. ESTOI is how much of the
talker survives, with the echo as loud as they are, and 10 dB below.

<!-- echo -->
| Engine | removed, raw | removed, aligned | echo rating, raw | aligned | talker ESTOI, 0 dB | 10 dB |
|---|---|---|---|---|---|---|
| untouched | 0.0 dB | 0.0 dB | 1.88 | 1.88 | 0.60 | 0.81 |
| **OpenVQE** | 14.6 dB | 14.6 dB | 4.16 | 4.15 | 0.67 | 0.87 |
| **OpenVQE**, fixed point | 14.6 dB | 14.6 dB | 4.18 | 4.22 | 0.67 | 0.87 |
| SpeexDSP, fixed point | 3.2 dB | 3.9 dB | 3.49 | 3.94 | 0.64 | 0.85 |
| SpeexDSP, float | 4.3 dB | 6.0 dB | 3.00 | 3.32 | 0.67 | 0.86 |
| WebRTC AEC | 6.7 dB | 14.0 dB | 3.36 | 4.41 | 0.59 | 0.79 |
| WebRTC AECM | 15.0 dB | 15.1 dB | 4.26 | 4.28 | 0.38 | 0.59 |
| HiSilicon | 2.9 dB | 7.6 dB | 2.97 | 3.76 | 0.61 | 0.81 |
| XM | 15.0 dB | 15.1 dB | 4.26 | 4.28 | 0.38 | 0.59 |
| Axera | 16.1 dB | 15.3 dB | 4.27 | 4.28 | 0.40 | 0.59 |
| Rockchip 3A ² | 1.0 dB | 25.5 dB | 2.11 | 3.91 | 0.56 | 0.74 |
| SigmaStar | 6.9 dB | 16.5 dB | 2.90 | 3.68 | 0.63 | 0.82 |
| Novatek ² | 4.7 dB | 11.4 dB | 2.71 | 3.57 | 0.64 | 0.83 |
| Novatek, no leakage estimate ² | 6.5 dB | 17.4 dB | 2.84 | 4.00 | 0.62 | 0.82 |
<!-- /echo -->

² With its own noise reduction on, which flatters the echo removed.

## High-pass filter, 16 kHz

Speech with as much hum and handling noise, 15 to 60 Hz, added; 32 held-out
clips. What a filter at 80 Hz takes off each band:

<!-- highpass -->
| Engine | 20–80 Hz | 300–1000 Hz |
|---|---|---|
| untouched | 0.0 dB | 0.0 dB |
| **OpenVQE** | -18.0 dB | 0.0 dB |
| **OpenVQE**, fixed point | -18.0 dB | 0.0 dB |
| HiSilicon | -11.0 dB | 0.0 dB |
<!-- /highpass -->

## Gain control, 16 kHz

A talker 25 dB over a steady room, at four levels, on 32 held-out clips. The
clip plays twice and the second time counts. "After a shout" goes from −40 to
−12 dBFS between the two. Levels are RMS while talking, dBFS: what matters is
how alike they are, since engines differ in what they aim for. Room brought up
is how much closer the background came to the talker. No engine clipped.

<!-- level -->
| Engine | −46 | −36 | −26 | −16 | after a shout | room brought up, at −26 | ESTOI, at −26 |
|---|---|---|---|---|---|---|---|
| untouched | -46.0 | -36.0 | -26.0 | -16.0 | -12.3 | 0.0 dB | 0.97 |
| **OpenVQE** | -22.0 | -20.3 | -20.3 | -20.2 | -17.3 | 1.2 dB | 0.97 |
| **OpenVQE**, fixed point | -22.0 | -20.2 | -20.2 | -20.2 | -17.3 | 1.2 dB | 0.97 |
| SpeexDSP, float | -26.7 | -26.7 | -26.6 | -26.6 | -24.5 | 2.0 dB | 0.97 |
| WebRTC AGC | -29.4 | -20.1 | -15.5 | -15.1 | -13.5 | 1.5 dB | 0.96 |
| HiSilicon | -22.1 | -16.4 | -16.0 | -15.8 | -14.3 | 4.3 dB | 0.94 |
<!-- /level -->

A −46 dBFS talker is out of reach of the 24 dB all of them were given:
OpenVQE's −22 is the most there is.

## CPU, 16 kHz

Median of three runs on 10 s from the held-out set, as a share of one core.
Compare within a column: the chips differ in speed. `bench/cpu.py` measures it.

Noise reduction:

<!-- cpu-ns -->
| Engine | Rockchip RV1109 | HiSilicon Hi3516EV300 | Novatek NT98566 | SigmaStar SSC33x | HiSilicon Hi3516AV300 | no FPU ³ |
|---|---|---|---|---|---|---|
| **OpenVQE** | 0.7 % | 1.1 % | 1.0 % | 1.3 % | 1.1 % |  |
| **OpenVQE**, fixed point |  |  |  |  |  | 3.8 % |
| SpeexDSP, fixed point | 1.1 % | 1.9 % | 2.1 % | 2.1 % | 1.9 % | 3.3 % |
| SpeexDSP, float | 1.7 % | 3.0 % | 2.5 % | 3.3 % | 2.8 % |  |
| WebRTC NS, fixed point | 1.3 % | 2.2 % | 2.4 % | 2.4 % | 2.2 % | 3.6 % |
| WebRTC NS, float | 4.2 % | 7.1 % | 9.8 % | 7.8 % | 7.2 % |  |
| RNNoise 0.1.1 | 17.3 % | 28.9 % | 29.1 % | 32.2 % | 28.4 % |  |
| GTCRN, 16-bit C | 5.6 % | 9.8 % | 7.8 % | 10.8 % | 8.6 % |  |
| HiSilicon |  | 1.8 % |  |  |  |  |
| Rockchip ANR | 0.9 % |  |  |  |  |  |
| SigmaStar |  |  |  | 2.8 % |  |  |
| Novatek ² |  |  | 3.3 % |  |  |  |
| HiSilicon, for Hi3516AV300 |  |  |  |  | 1.8 % |  |
<!-- /cpu-ns -->

Echo cancellation:

<!-- cpu-aec -->
| Engine | Rockchip RV1109 | HiSilicon Hi3516EV300 | Novatek NT98566 | SigmaStar SSC33x | HiSilicon Hi3516AV300 | no FPU ³ |
|---|---|---|---|---|---|---|
| **OpenVQE** | 3.2 % | 5.4 % | 4.6 % | 6.0 % | 5.0 % |  |
| **OpenVQE**, fixed point |  |  |  |  |  | 15.6 % |
| SpeexDSP, fixed point | 5.2 % | 8.5 % | 8.2 % | 9.5 % | 8.4 % | 12.1 % |
| SpeexDSP, float | 4.9 % | 8.5 % | 8.2 % | 9.4 % | 7.9 % |  |
| WebRTC AEC | 6.2 % | 10.3 % | 9.3 % | 11.5 % | 10.4 % |  |
| WebRTC AECM | 2.1 % | 3.3 % | 3.2 % | 3.7 % | 3.4 % | 4.9 % |
| HiSilicon |  | 7.6 % |  |  |  |  |
| Rockchip 3A ² | 7.1 % |  |  |  |  |  |
| SigmaStar |  |  |  | 6.2 % |  |  |
| Novatek ² |  |  | 9.8 % |  |  |  |
| HiSilicon, for Hi3516AV300 |  |  |  |  | 7.6 % |  |
<!-- /cpu-aec -->

Gain control alone:

<!-- cpu-agc -->
| Engine | Rockchip RV1109 | HiSilicon Hi3516EV300 | Novatek NT98566 | SigmaStar SSC33x | HiSilicon Hi3516AV300 | no FPU ³ |
|---|---|---|---|---|---|---|
| **OpenVQE** | 0.8 % | 1.3 % | 1.1 % | 1.4 % | 1.2 % |  |
| **OpenVQE**, fixed point |  |  |  |  |  | 1.9 % |
| SpeexDSP, float | 1.8 % | 3.0 % | 2.6 % | 3.4 % | 3.0 % |  |
| WebRTC AGC | 0.2 % | 0.3 % | 0.3 % | 0.4 % | 0.3 % |  |
| HiSilicon |  | 1.9 % |  |  |  |  |
<!-- /cpu-agc -->

³ Builds for an ARM926, which has no floating point, timed on the
Hi3516EV300's Cortex-A7: we had no ARM926 at hand. An ARM926 is slower, so
read the column for how the engines compare. There OpenVQE's floating-point
build takes 16 % for noise and 101 % for echo.

GTCRN's row is the hand-written version, [gtcrn.md](gtcrn.md). C generated from
the same network took 96 % of the Hi3516EV300.

## Size

What an engine adds to a Cortex-A7 program and to its squashfs (xz), by
`bench/size.py`. Open engines count with the maths functions they pull in.
Vendor libraries count whole, including stages we did not use.

<!-- size -->
| What | Code and constants | In a compressed image |
|---|---|---|
| **OpenVQE**, all of it | 36 KB | 25 KB |
| SpeexDSP, fixed point, noise and echo | 85 KB | 72 KB |
| SpeexDSP, float, noise and echo | 74 KB | 50 KB |
| WebRTC NS, NSX, AEC and AECM | 166 KB | 119 KB |
| RNNoise 0.1.1 | 135 KB | 134 KB |
| HiSilicon, noise | 48 KB | 22 KB |
| HiSilicon, echo | 58 KB | 29 KB |
| Axera, whole library | 182 KB | 92 KB |
| Goke, whole library | 187 KB | 90 KB |
| Rockchip 3A, whole library | 66 KB | 30 KB |
| GTCRN, 16-bit C | 130 KB | 110 KB |
| **OpenVQE**, fixed point, all of it | 34 KB | 25 KB |
<!-- /size -->

## What was run

Vendor libraries are named by the start of their SHA-256. They cannot be
published, nor can the programs that call them, so their rows can be recomputed
from `results/scores.csv` but not rerun from here.

<!-- engines -->
| Engine | What was run | Where | Settings |
|---|---|---|---|
| untouched | `engines/passthrough.c` | x86-64 | defaults |
| **OpenVQE** | `src/` | x86-64 | defaults |
| **OpenVQE**, fixed point | `src/fixed.c` | x86-64 | defaults |
| SpeexDSP, fixed point | SpeexDSP | x86-64 | defaults |
| SpeexDSP, float | SpeexDSP | x86-64 | defaults |
| WebRTC NS, fixed point | WebRTC, C cores | x86-64 | defaults |
| WebRTC NS, float | WebRTC, C cores | x86-64 | defaults |
| WebRTC AEC | WebRTC, C cores | x86-64 | `aec_level=0`, chosen on `tune` |
| WebRTC AECM | WebRTC, C cores | x86-64 | defaults |
| WebRTC AGC | WebRTC, C cores | x86-64 | up to 24 dB of gain |
| RNNoise 0.1.1 | RNNoise | x86-64 | defaults |
| GTCRN | GTCRN, ONNX Runtime | x86-64 | defaults |
| GTCRN, 16-bit C | `engines/gtcrn_net.h`, the same weights | x86-64 | defaults |
| HiSilicon | `libhive_ANR.so` 2824cc44…, `libhive_AEC.so` b32b6a22…, `libhive_AGC.so` 85b3a1bc…, `libhive_HPF.so` a63db709… | QEMU | gain: target −3, 24 dB, speed 3 |
| Goke, one stage ¹ | `libvqe_talkv2.so` 084cb450… | QEMU | `pnr` only |
| XM | `libxmaudio3a.a` 7cf54996… | QEMU | defaults |
| Axera | `libax_audio_3a.so` 0b4ceae9… | QEMU | defaults |
| Rockchip ANR | `libRKAP_ANR.so` 07666054… | RV1109 | defaults |
| Rockchip 3A ² | `libRKAP_3A.so` 8a4f605b… | RV1109 | the SDK's parameter file |
| SigmaStar | `libAPC_LINUX.a` dcb76ccb…, `libAEC_LINUX.a` fb2864b6… | SSC33x | `anr_speed=2` on `tune` |
| Novatek ² | `anr.o` 5e8a42d9…, `aud_aec.o` 164bbc21… | QEMU | `nr_db=25`, `filter_len=1024`, `aec_frame=128` on `tune` |
| Novatek, no leakage estimate ² | the same | QEMU | and `leak_est=0` |
| HiSilicon, for Hi3516AV300 | `libhive_ANR.so` 2f4edc18…, `libhive_AEC.so` cfa4c590… | Hi3516AV300, CPU only | defaults |
<!-- /engines -->

## What this does not show

- Anyka, Ingenic and Fullhan engines are not measured.
- Automatic scores only: nobody has rated these clips by ear.
- All sound is from public datasets, none from a camera's own microphone.
