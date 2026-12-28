# Results

Every table here is written by `bench/report.py` from the files in `results/`,
clip by clip scores included. `scripts/reproduce.sh` gets the open engines'
scores again from a clean clone. [spec.md](spec.md) says what the engine has
to reach, [method.md](method.md) what the scores mean.

- **Echo: OpenVQE beats the Hi3516EV200's engine on echo removed, echo rating
  and talker clarity, whether or not the echo's delay is known.** The
  Hi3516CV610's new canceller is much better than that one, and
  [still behind](#hisilicon-by-generation) when the delay is not known. With
  an unknown delay OpenVQE removes more on average than any engine here. The
  nearest, AECM, XM, Axera, and TalkVQE V2 with its noise stage on, take more of
  the talker with it.
- **It is not the best at everything.** With the delay known and noise reduction on
  in all three, TalkVQE V2 and Rockchip remove 2 dB more on average, inside the
  error of 16 clips ([more below](#echo-and-noise-together)), and WebRTC AEC has a
  slightly better echo rating. In the first two seconds SigmaStar removes
  [3 dB more](#the-first-seconds-and-clocks-that-drift). SigmaStar and
  Rockchip rate better for other damage when both ends talk (`deg_mos`).
- **Noise: OpenVQE keeps talkers a little clearer than the Hi3516EV200's
  engine at every level** (0.005 to 0.013 of ESTOI, small but beyond the error), with a
  DNSMOS as good or better, for 1.1 instead of 1.8 % of the same core. No vendor
  is clearly ahead of plain SpeexDSP. The two neural
  engines score far higher. RNNoise needs 17 to 32 % of a core, **GTCRN, written
  by hand in 16 bits, 6 to 11 %**, with the better scores of the two.
- **Gain: OpenVQE brings near and distant talkers to one level, as far as its
  24 dB reach, and brings the room up less than SpeexDSP's or
  any HiSilicon engine we ran.** SpeexDSP holds the
  level as well, the Hi3516EV200's to 0.6 dB. WebRTC's takes a quarter of the CPU, but
  leaves a distant talker 5 to 14 dB quieter than a near one. In the seconds
  after a shout OpenVQE is still 3 dB too loud.
- **Without floating point: the fixed-point build scores the same** and gives
  the same samples on every processor. On an ARM926 it costs
  less than SpeexDSP's: 21.4 against 23.9 % for echo, 4.8 against 5.3 % for noise. The
  Hi3516CV300's own engine takes 26.7 and 3.8 %. With floating point, use the other
  build: on a Cortex-A7 this one takes over twice as much.
- **No engine tested helped a speech recogniser.** It made the fewest mistakes
  on untouched sound.

## Noise reduction, 16 kHz

DNSMOS overall / ESTOI on 32 held-out clips. Higher is better.

<!-- noise -->
| Engine | −5 dB | 5 dB | 15 dB | quiet talker |
|---|---|---|---|---|
| untouched | 1.50 / 0.47 | 2.20 / 0.72 | 2.81 / 0.89 | 2.20 / 0.72 |
| **OpenVQE** | 1.71 / 0.48 | 2.55 / 0.73 | 2.94 / 0.90 | 2.55 / 0.73 |
| **OpenVQE**, fixed point | 1.72 / 0.48 | 2.55 / 0.73 | 2.94 / 0.90 | 2.55 / 0.73 |
| SpeexDSP, fixed point | 1.58 / 0.48 | 2.46 / 0.73 | 2.89 / 0.89 | 2.46 / 0.71 |
| SpeexDSP, float | 1.58 / 0.49 | 2.47 / 0.73 | 2.89 / 0.89 | 2.46 / 0.71 |
| WebRTC NS, fixed point | 1.68 / 0.46 | 2.47 / 0.70 | 2.83 / 0.86 | 2.46 / 0.70 |
| WebRTC NS, float | 1.67 / 0.46 | 2.46 / 0.70 | 2.82 / 0.86 | 2.45 / 0.70 |
| RNNoise 0.1.1 | 2.08 / 0.49 | 2.65 / 0.76 | 3.04 / 0.92 | 2.61 / 0.77 |
| GTCRN | 2.39 / 0.60 | 2.90 / 0.82 | 3.21 / 0.92 | 2.76 / 0.79 |
| GTCRN, 16-bit C | 2.39 / 0.60 | 2.90 / 0.82 | 3.22 / 0.92 | 2.76 / 0.79 |
| HiSilicon Hi3516EV200 | 1.67 / 0.47 | 2.41 / 0.72 | 2.90 / 0.89 | 2.36 / 0.72 |
| HiSilicon Hi3516CV610, classic | 1.67 / 0.47 | 2.41 / 0.72 | 2.90 / 0.89 | 2.36 / 0.72 |
| HiSilicon Hi3516CV610, TalkVQE V2 | 1.87 / 0.43 | 2.45 / 0.66 | 2.80 / 0.81 | 2.40 / 0.66 |
| HiSilicon Hi3516CV610, TalkVQE V2 ⁴ | 1.68 / 0.45 | 2.45 / 0.69 | 2.84 / 0.85 | 2.44 / 0.69 |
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
| HiSilicon Hi3516EV200 | 4.4 % (+0.0 to +2.4) | 28.6 % (+3.9 to +13.2) |
| Goke, one stage ¹ | 4.5 % (-0.2 to +2.8) | 26.8 % (+2.9 to +9.0) |
<!-- /words -->

## Clicks that come back, 16 kHz

Two clicks in every period of some electronics, laid over speech in a quiet
room ([how they are made](method.md#clicks-that-come-back)). How much quieter
those in the pauses got, then ESTOI and DNSMOS overall of the whole clip.

<!-- clicks -->
| Engine | soft: quieter by | ESTOI | DNSMOS | loud: quieter by | ESTOI | DNSMOS |
|---|---|---|---|---|---|---|
| untouched | 0.0 dB | 0.83 | 2.59 | 0.0 dB | 0.63 | 1.83 |
| **OpenVQE** | 33.2 dB | 0.88 | 2.92 | 40.2 dB | 0.83 | 2.61 |
| **OpenVQE**, fixed point | 33.3 dB | 0.88 | 2.92 | 40.4 dB | 0.83 | 2.61 |
| SpeexDSP, fixed point | 13.6 dB | 0.86 | 2.78 | 13.1 dB | 0.66 | 2.21 |
| SpeexDSP, float | 13.8 dB | 0.86 | 2.78 | 13.1 dB | 0.66 | 2.21 |
| WebRTC NS, fixed point | 16.7 dB | 0.83 | 2.68 | 12.5 dB | 0.65 | 2.04 |
| WebRTC NS, float | 16.9 dB | 0.83 | 2.67 | 13.0 dB | 0.64 | 2.13 |
| RNNoise 0.1.1 | 9.0 dB | 0.85 | 2.65 | 7.7 dB | 0.64 | 2.00 |
| GTCRN, 16-bit C | 36.8 dB | 0.89 | 3.05 | 38.0 dB | 0.72 | 2.36 |
<!-- /clicks -->

## Echo cancellation, 16 kHz

16 far-end clips and 16 clips of a known talker over a real echo, held out.
`raw` is the recording as made; in `aligned` the echo's delay is taken out of
the reference. The echo rating is AECMOS, 1 to 5. ESTOI is how much of the
talker survives, with the echo as loud as they are, and 10 dB below.

<!-- echo -->
| Engine | removed, raw | removed, aligned | echo rating, raw | aligned | talker ESTOI, 0 dB | 10 dB |
|---|---|---|---|---|---|---|
| untouched | 0.0 dB | 0.0 dB | 1.88 | 1.88 | 0.60 | 0.81 |
| **OpenVQE** | 20.8 dB | 20.9 dB | 4.29 | 4.27 | 0.67 | 0.87 |
| **OpenVQE**, fixed point | 21.0 dB | 21.2 dB | 4.29 | 4.30 | 0.67 | 0.87 |
| SpeexDSP, fixed point | 3.2 dB | 3.9 dB | 3.49 | 3.94 | 0.64 | 0.85 |
| SpeexDSP, float | 4.3 dB | 6.0 dB | 3.00 | 3.32 | 0.67 | 0.86 |
| WebRTC AEC | 6.7 dB | 14.0 dB | 3.36 | 4.41 | 0.59 | 0.79 |
| WebRTC AECM | 15.0 dB | 15.1 dB | 4.26 | 4.28 | 0.38 | 0.59 |
| **OpenVQE** ² | 23.3 dB | 23.1 dB | 4.06 | 4.11 | 0.67 | 0.87 |
| SpeexDSP, float ² | 9.0 dB | 12.4 dB | 2.74 | 3.14 | 0.70 | 0.86 |
| WebRTC AEC and NS, float ² | 8.5 dB | 16.7 dB | 2.97 | 3.91 | 0.57 | 0.78 |
| HiSilicon Hi3516EV200 | 2.9 dB | 7.6 dB | 2.97 | 3.76 | 0.61 | 0.81 |
| HiSilicon Hi3516CV610, classic | 2.9 dB | 7.7 dB | 2.81 | 3.54 | 0.61 | 0.81 |
| HiSilicon Hi3516CV610, TalkVQE V2 | 8.7 dB | 13.5 dB | 3.47 | 4.01 | 0.62 | 0.83 |
| HiSilicon Hi3516CV610, TalkVQE V2 ⁴ | 17.0 dB | 25.5 dB | 3.01 | 3.70 | 0.58 | 0.76 |
| XM | 15.0 dB | 15.1 dB | 4.26 | 4.28 | 0.38 | 0.59 |
| Axera | 16.1 dB | 15.3 dB | 4.27 | 4.28 | 0.40 | 0.59 |
| Rockchip 3A ² | 1.0 dB | 25.5 dB | 2.11 | 3.91 | 0.56 | 0.74 |
| SigmaStar | 6.9 dB | 16.5 dB | 2.90 | 3.68 | 0.63 | 0.82 |
| Novatek ² | 4.7 dB | 11.4 dB | 2.71 | 3.57 | 0.64 | 0.83 |
| Novatek, no leakage estimate ² | 6.5 dB | 17.4 dB | 2.84 | 4.00 | 0.62 | 0.82 |
<!-- /echo -->

² With its own noise reduction on, which flatters the echo removed.

### Echo and noise together

Rockchip's engine cannot be scored without its noise reduction, so the fair
comparison has it on everywhere: the rows marked ². Against the two that remove
most, clip by clip:

| OpenVQE ² less the other | Rockchip 3A | TalkVQE V2 with `nr` |
|---|---|---|
| Removed, delay not known | **+22.2 dB** (+10.8 to +33.3) | +6.1 dB (−3.1 to +17.0) |
| Removed, delay known | −2.3 dB (−11.6 to +5.1) | −2.3 dB (−7.9 to +3.3) |
| Echo rating, delay not known | **+1.99** (+1.35 to +2.52) | **+1.08** (+0.55 to +1.66) |
| Echo rating, delay known | +0.16 (−0.20 to +0.56) | **+0.37** (+0.04 to +0.71) |
| Both talk: other damage, delay known | −0.18 (−0.40 to +0.02) | −0.09 (−0.39 to +0.17) |
| Talker ESTOI, 0 dB | **+0.12** (+0.09 to +0.14) | **+0.09** (+0.07 to +0.12) |

In brackets the 95 % interval; bold where it leaves out zero.

An earlier version was 9.1 dB behind TalkVQE V2 at a known delay. On some clips the
speaker distorts or moves so much that no linear filter finds the echo, and
nothing else looked for it. Now the engine also follows how the microphone's
loudness moves with the speaker's (`unfound()` in `src/openvqe.c`). That removes
5.9 dB more, 6.2 with noise reduction, and has a price: when both ends talk, the
rating for other damage fell by 0.1. The echo rating and the talker's ESTOI
stayed within 0.01 to 0.03. It was built and tuned on `dev`. `test` had already
shown us the gap, though not how to close it, and was scored twice: after the first
time we found, on `dev`, that a talker in the first seconds could be taken for echo,
and corrected that. No figure moved by more than 0.1 dB or 0.05 of a rating.

### The first seconds, and clocks that drift

What an engine does before it has learnt the echo, with the delay known except in the one
column. The talker's columns are ESTOI and level, over the first 4 s from the
talker's first word; after turns, over 4 s of both talking that follow 8 s of echo
and 4 s of the talker alone.

<!-- start -->
| Engine | removed, 0–2 s | 2–4 s | 4–8 s | 4–8 s, delay unknown | talker from the start, 0 dB | 10 dB | after turns |
|---|---|---|---|---|---|---|---|
| untouched | 0.0 dB | 0.0 dB | 0.0 dB | 0.0 dB | 0.59, -0.0 dB | 0.80, 0.0 dB | 0.61, -0.0 dB |
| **OpenVQE** | 10.0 dB | 16.5 dB | 17.6 dB | 19.6 dB | 0.63, -1.5 dB | 0.81, -0.6 dB | 0.70, -1.6 dB |
| **OpenVQE**, fixed point | 9.9 dB | 16.0 dB | 17.5 dB | 19.5 dB | 0.63, -1.5 dB | 0.81, -0.6 dB | 0.70, -1.6 dB |
| SpeexDSP, fixed point | 2.8 dB | 4.6 dB | 4.9 dB | 3.8 dB | 0.62, -0.5 dB | 0.81, -0.5 dB | 0.66, -0.6 dB |
| SpeexDSP, float | 3.1 dB | 5.1 dB | 6.6 dB | 4.7 dB | 0.65, -0.5 dB | 0.83, -0.5 dB | 0.70, -0.5 dB |
| WebRTC AEC | 8.3 dB | 14.0 dB | 13.9 dB | 7.7 dB | 0.62, -2.5 dB | 0.82, -1.4 dB | 0.61, -4.1 dB |
| WebRTC AECM | 13.5 dB | 16.9 dB | 14.6 dB | 13.9 dB | 0.30, -9.2 dB | 0.41, -7.3 dB | 0.38, -8.4 dB |
| **OpenVQE** ² | 14.7 dB | 21.4 dB | 21.8 dB | 23.5 dB | 0.61, -2.7 dB | 0.79, -1.3 dB | 0.69, -1.6 dB |
| SpeexDSP, float ² | 4.6 dB | 10.6 dB | 13.9 dB | 10.4 dB | 0.66, -1.3 dB | 0.82, -1.1 dB | 0.73, -1.4 dB |
| WebRTC AEC and NS, float ² | 13.2 dB | 19.5 dB | 17.3 dB | 10.0 dB | 0.59, -5.0 dB | 0.77, -3.1 dB | 0.60, -4.2 dB |
| HiSilicon Hi3516EV200 | 6.2 dB | 6.0 dB | 6.2 dB | 2.7 dB | 0.59, -1.1 dB | 0.78, -0.7 dB | 0.65, -1.1 dB |
| HiSilicon Hi3516CV610, classic | 6.2 dB | 6.2 dB | 6.3 dB | 2.7 dB | 0.59, -1.1 dB | 0.78, -0.7 dB | 0.65, -1.1 dB |
| HiSilicon Hi3516CV610, TalkVQE V2 | 8.8 dB | 12.6 dB | 13.1 dB | 9.0 dB | 0.60, -1.8 dB | 0.80, -1.0 dB | 0.68, -1.7 dB |
| HiSilicon Hi3516CV610, TalkVQE V2 ⁴ | 21.8 dB | 23.9 dB | 25.7 dB | 20.7 dB | 0.53, -8.2 dB | 0.70, -6.7 dB | 0.63, -5.0 dB |
| XM | 13.5 dB | 16.8 dB | 14.6 dB | 13.9 dB | 0.30, -9.2 dB | 0.41, -7.3 dB | 0.37, -8.4 dB |
| Axera | 13.3 dB | 17.6 dB | 16.4 dB | 15.4 dB | 0.31, -9.3 dB | 0.41, -7.8 dB | 0.36, -9.7 dB |
| Rockchip 3A ² | -1.4 dB | 23.2 dB | 34.5 dB | 7.2 dB | 0.57, 4.4 dB | 0.73, 2.7 dB | 0.64, 4.3 dB |
| SigmaStar | 12.8 dB | 20.0 dB | 19.6 dB | 11.4 dB | 0.63, -3.2 dB | 0.80, -2.2 dB | 0.69, -3.0 dB |
| Novatek ² | 7.5 dB | 12.1 dB | 13.3 dB | 7.6 dB | 0.64, -1.5 dB | 0.81, -0.9 dB | 0.71, -0.9 dB |
| Novatek, no leakage estimate ² | 9.0 dB | 16.8 dB | 19.9 dB | 10.2 dB | 0.61, -2.0 dB | 0.80, -1.0 dB | 0.66, -2.0 dB |
<!-- /start -->

And with the speaker's clock 200 ppm off the microphone's, either way, as two
crystals can be:

<!-- drift -->
| Engine | removed, no drift | +200 ppm | −200 ppm | talker, no drift | +200 ppm | −200 ppm |
|---|---|---|---|---|---|---|
| untouched | 0.0 dB | 0.0 dB | 0.0 dB | 0.82 | 0.82 | 0.82 |
| **OpenVQE** | 13.9 dB | 12.4 dB | 12.8 dB | 0.88 | 0.84 | 0.84 |
| **OpenVQE**, fixed point | 14.1 dB | 12.3 dB | 12.9 dB | 0.87 | 0.83 | 0.84 |
| SpeexDSP, fixed point | 4.1 dB | 0.5 dB | 0.4 dB | 0.87 | 0.78 | 0.79 |
| SpeexDSP, float | 4.9 dB | 1.7 dB | 1.7 dB | 0.88 | 0.82 | 0.82 |
| WebRTC AEC | 12.3 dB | 10.6 dB | 11.8 dB | 0.80 | 0.78 | 0.78 |
| WebRTC AECM | 12.9 dB | 13.0 dB | 12.7 dB | 0.59 | 0.61 | 0.61 |
| **OpenVQE** ² | 16.8 dB | 15.0 dB | 15.8 dB | 0.87 | 0.84 | 0.84 |
| SpeexDSP, float ² | 11.6 dB | 8.0 dB | 7.2 dB | 0.89 | 0.83 | 0.83 |
| WebRTC AEC and NS, float ² | 15.4 dB | 13.0 dB | 14.9 dB | 0.79 | 0.77 | 0.77 |
| HiSilicon Hi3516EV200 | 9.7 dB | 7.1 dB | 7.5 dB | 0.83 | 0.82 | 0.82 |
| HiSilicon Hi3516CV610, classic | 9.7 dB | 7.1 dB | 7.5 dB | 0.83 | 0.82 | 0.82 |
| HiSilicon Hi3516CV610, TalkVQE V2 | 11.6 dB | 8.0 dB | 9.2 dB | 0.85 | 0.83 | 0.83 |
| HiSilicon Hi3516CV610, TalkVQE V2 ⁴ | 21.1 dB | 14.4 dB | 15.9 dB | 0.78 | 0.76 | 0.76 |
| XM | 12.9 dB | 13.0 dB | 12.7 dB | 0.59 | 0.61 | 0.61 |
| Axera | 13.2 dB | 12.7 dB | 13.6 dB | 0.58 | 0.58 | 0.59 |
| Rockchip 3A ² | 15.4 dB | 0.6 dB | 0.6 dB | 0.80 | 0.77 | 0.77 |
| SigmaStar | 14.6 dB | 12.7 dB | 13.1 dB | 0.85 | 0.82 | 0.82 |
| Novatek ² | 10.6 dB | 8.1 dB | 8.6 dB | 0.87 | 0.83 | 0.83 |
| Novatek, no leakage estimate ² | 15.7 dB | 11.6 dB | 12.0 dB | 0.84 | 0.83 | 0.83 |
<!-- /drift -->

Clip by clip, against the 95 % interval:

- **In the first two seconds OpenVQE removes 10.0 dB**, 1.7 more than WebRTC AEC and
  1.2 more than TalkVQE V2 (the last inside the error). SigmaStar removes 2.8 dB
  more, and with noise reduction on in both TalkVQE V2 removes 6.6 more. From the
  fifth second OpenVQE is level with both.
- **A talker from the first word** comes through clearer than with the Hi3516EV200's
  engine and Rockchip's, and a little less clear than with SpeexDSP (0.02 of ESTOI),
  which removes a third as much. The engines that remove most in those seconds take
  5 to 10 dB off the talker: AECM, XM, Axera and TalkVQE V2 with noise reduction.
- **Drift costs every linear canceller something.** OpenVQE loses 1.1 to 1.5 dB,
  after its filter was made to follow faster; SpeexDSP two thirds or more of what it
  removed. The talker is less clear as well, 0.84 against 0.87 of ESTOI. TalkVQE V2 loses 2.4 to 3.6 dB, and 5 to 7 with noise reduction, which ends
  its lead over OpenVQE. **Rockchip's stops cancelling: 15.4 dB without drift, 0.6
  with it.** It also raises everything by 3 dB, which counts against what it removed.

OpenVQE used to remove 5.3 dB in the first two seconds: it did nothing until it was sure of the
echo's delay. Now it takes the delay to be short from the first block, moves the filter
once the search is sure, and gives up after a second of the speaker if it is not. For that
second it also pushes down harder what looks like the filter's estimate. The price
is 0.02 of ESTOI for a talker 10 dB above the echo in those seconds, and 0.03 of the
damage rating where the microphone never hears the speaker. The giving up was added after a
first run on `test` had shown that second loss; how long to wait was chosen on cases made
from `dev`.

These cases have been run on `test` three times, for faults in the cases and not
in an engine: first the recordings' own delay was left in, which
engines that do not search for it cannot help; then the drifting echo came 20 ms late,
which is further than Rockchip's looks. The faster filter (`FORGET`) was chosen on `dev`,
where it was better in all versions of the cases, before the first run.

⁴ Echo with its `nr` stage on, which flatters the echo removed; in the noise
table, its `pnr` stage in place of `nr`.

## High-pass filter, 16 kHz

Speech with as much hum and handling noise, 15 to 60 Hz, added; 32 held-out
clips. What a filter at 80 Hz takes off each band:

<!-- highpass -->
| Engine | 20–80 Hz | 300–1000 Hz |
|---|---|---|
| untouched | 0.0 dB | 0.0 dB |
| **OpenVQE** | -18.0 dB | 0.0 dB |
| **OpenVQE**, fixed point | -18.0 dB | 0.0 dB |
| HiSilicon Hi3516EV200 | -11.0 dB | 0.0 dB |
| HiSilicon Hi3516CV610, classic | -11.0 dB | 0.0 dB |
<!-- /highpass -->

## Gain control, 16 kHz

A talker 25 dB over a steady room, at four levels, on 32 held-out clips. The
clip plays twice and the second time counts. "After a shout" goes from −40 to
−12 dBFS between the two. Levels are RMS while talking, dBFS: what matters is
how alike they are, since engines differ in what they aim for. Room brought up
is how much closer the background came to the talker. Only TalkVQE V2 clipped,
up to 3 % of samples after a shout: its limiter is a separate stage, off here.

<!-- level -->
| Engine | −46 | −36 | −26 | −16 | after a shout | room brought up, at −26 | ESTOI, at −26 |
|---|---|---|---|---|---|---|---|
| untouched | -46.0 | -36.0 | -26.0 | -16.0 | -12.3 | 0.0 dB | 0.97 |
| **OpenVQE** | -22.0 | -20.3 | -20.3 | -20.2 | -17.3 | 1.2 dB | 0.97 |
| **OpenVQE**, fixed point | -22.0 | -20.2 | -20.2 | -20.2 | -17.2 | 1.2 dB | 0.97 |
| SpeexDSP, float | -26.7 | -26.7 | -26.6 | -26.6 | -24.5 | 2.0 dB | 0.97 |
| WebRTC AGC | -29.4 | -20.1 | -15.5 | -15.1 | -13.5 | 1.5 dB | 0.96 |
| HiSilicon Hi3516EV200 | -22.1 | -16.4 | -16.0 | -15.8 | -14.3 | 4.3 dB | 0.94 |
| HiSilicon Hi3516CV610, classic | -22.1 | -16.4 | -16.0 | -15.8 | -14.3 | 4.3 dB | 0.94 |
| HiSilicon Hi3516CV610, TalkVQE V2 | -22.2 | -14.6 | -11.4 | -10.0 | -9.0 | 6.4 dB | 0.92 |
<!-- /level -->

A −46 dBFS talker is out of reach of the 24 dB all of them were given:
OpenVQE's −22 is the most there is.

## CPU, 16 kHz

Median of three runs on 10 s from the held-out set, as a share of one core.
Compare within a column: the chips differ in speed. `bench/cpu.py` measures it.

Noise reduction:

<!-- cpu-ns -->
| Engine | Rockchip RV1109 | HiSilicon Hi3516EV300 | Novatek NT98566 | SigmaStar SSC33x | HiSilicon Hi3516AV300 | HiSilicon Hi3516CV300 ³ |
|---|---|---|---|---|---|---|
| **OpenVQE** | 0.7 % | 1.1 % | 1.0 % | 1.3 % | 1.1 % |  |
| **OpenVQE**, fixed point |  | 3.1 % |  |  |  | 4.7 % |
| SpeexDSP, fixed point | 1.1 % | 1.9 % | 2.1 % | 2.1 % | 1.9 % | 5.3 % |
| SpeexDSP, float | 1.7 % | 3.0 % | 2.5 % | 3.3 % | 2.8 % |  |
| WebRTC NS, fixed point | 1.3 % | 2.2 % | 2.4 % | 2.4 % | 2.2 % | 5.6 % |
| WebRTC NS, float | 4.2 % | 7.1 % | 9.8 % | 7.8 % | 7.2 % |  |
| RNNoise 0.1.1 | 17.3 % | 28.9 % | 29.1 % | 32.2 % | 28.4 % |  |
| GTCRN, 16-bit C | 5.6 % | 9.8 % | 7.8 % | 10.8 % | 8.6 % | 188.1 % |
| HiSilicon Hi3516CV300 |  |  |  |  |  | 3.8 % |
| HiSilicon Hi3516EV200 |  | 1.8 % |  |  |  |  |
| HiSilicon Hi3516CV610, classic |  | 1.9 % |  |  |  |  |
| HiSilicon Hi3516CV610, TalkVQE V2 |  | 2.0 % |  |  |  |  |
| HiSilicon Hi3516CV610, TalkVQE V2 ⁴ |  | 6.9 % |  |  |  |  |
| Rockchip ANR | 0.9 % |  |  |  |  |  |
| SigmaStar |  |  |  | 2.8 % |  |  |
| Novatek ² |  |  | 3.3 % |  |  |  |
| HiSilicon Hi3516AV300 |  |  |  |  | 1.8 % |  |
<!-- /cpu-ns -->

Echo cancellation:

<!-- cpu-aec -->
| Engine | Rockchip RV1109 | HiSilicon Hi3516EV300 | Novatek NT98566 | SigmaStar SSC33x | HiSilicon Hi3516AV300 | HiSilicon Hi3516CV300 ³ |
|---|---|---|---|---|---|---|
| **OpenVQE** | 2.8 % | 4.5 % | 3.9 % | 5.1 % | 4.2 % |  |
| **OpenVQE**, fixed point |  | 11.0 % |  |  |  | 21.4 % |
| SpeexDSP, fixed point | 5.2 % | 8.5 % | 8.2 % | 9.5 % | 8.4 % | 23.9 % |
| SpeexDSP, float | 4.9 % | 8.5 % | 8.2 % | 9.4 % | 7.9 % |  |
| WebRTC AEC | 6.2 % | 10.3 % | 9.3 % | 11.5 % | 10.4 % |  |
| WebRTC AECM | 2.1 % | 3.3 % | 3.2 % | 3.7 % | 3.4 % | 8.1 % |
| **OpenVQE** ² |  | 4.5 % |  |  |  |  |
| SpeexDSP, float ² |  | 8.3 % |  |  |  |  |
| WebRTC AEC and NS, float ² |  | 17.9 % |  |  |  |  |
| HiSilicon Hi3516CV300 |  |  |  |  |  | 26.7 % |
| HiSilicon Hi3516EV200 |  | 7.6 % |  |  |  |  |
| HiSilicon Hi3516CV610, classic |  | 8.0 % |  |  |  |  |
| HiSilicon Hi3516CV610, TalkVQE V2 |  | 12.3 % |  |  |  |  |
| HiSilicon Hi3516CV610, TalkVQE V2 ⁴ |  | 13.8 % |  |  |  |  |
| Rockchip 3A ² | 7.1 % |  |  |  |  |  |
| SigmaStar |  |  |  | 6.2 % |  |  |
| Novatek ² |  |  | 9.8 % |  |  |  |
| HiSilicon Hi3516AV300 |  |  |  |  | 7.6 % |  |
<!-- /cpu-aec -->

Gain control alone:

<!-- cpu-agc -->
| Engine | Rockchip RV1109 | HiSilicon Hi3516EV300 | Novatek NT98566 | SigmaStar SSC33x | HiSilicon Hi3516AV300 | HiSilicon Hi3516CV300 ³ |
|---|---|---|---|---|---|---|
| **OpenVQE** | 0.8 % | 1.2 % | 1.1 % | 1.4 % | 1.2 % |  |
| **OpenVQE**, fixed point |  | 1.7 % |  |  |  | 2.9 % |
| SpeexDSP, float | 1.8 % | 3.0 % | 2.6 % | 3.4 % | 3.0 % |  |
| WebRTC AGC | 0.2 % | 0.3 % | 0.3 % | 0.4 % | 0.3 % | 0.8 % |
| HiSilicon Hi3516CV300 |  |  |  |  |  | 4.8 % |
| HiSilicon Hi3516EV200 |  | 1.9 % |  |  |  |  |
| HiSilicon Hi3516CV610, classic |  | 1.9 % |  |  |  |  |
| HiSilicon Hi3516CV610, TalkVQE V2 |  | 0.9 % |  |  |  |  |
<!-- /cpu-agc -->

³ An ARM926, without floating point, so only fixed-point builds are practical.
The Hi3516CV610 rows were timed on the Hi3516EV300, whose Cortex-A7 is
the same kind of core: we had no Hi3516CV610 at hand.

GTCRN's row is the hand-written version, [gtcrn.md](gtcrn.md). C generated from
the same network took 96 % of the Hi3516EV300.

## HiSilicon by generation

"HiSilicon" is not one engine. We looked at the libraries of the Hi3516CV300,
Hi3516EV200, Hi3516CV500, Hi3516CV610 and Hi3519DV500 SDKs, and ran those of
the first four chips; quality is scored for the Hi3516EV200 and Hi3516CV610.

- **The classic engine hardly changed.** The Hi3516CV610's noise stage gives
  the Hi3516EV200's scores on every held-out clip, and its high-pass and gain
  stages the same averages. Its echo stage differs a little.
- **TalkVQE V2 is new code, and what to compare with on a Hi3516CV610.** It
  works at 16 kHz only.
- **Echo, noise reduction off:** it removes 6 dB more than the classic stage.
  OpenVQE removes 11.8 dB more than it with an unknown delay and 7.0 with a
  known one, keeps the talker clearer (0.03 to 0.05 of ESTOI), and takes 4.5
  instead of 12.3 % of a core. When both ends talk, TalkVQE V2 has the better
  rating for other damage, by 0.3 to 0.45. With noise reduction on in both they
  [remove as much](#echo-and-noise-together) within the error.
- **Noise:** its `nr` scores higher in DNSMOS than OpenVQE at −5 dB and lower
  at the other levels, and loses 0.05 to 0.08 of ESTOI at every level. GTCRN is
  far ahead of both.
- **Neural networks: only against wind.** Tracing each stage, only the wind
  stage (`wnr`) ran any. We have no wind clips, so it is not scored; on
  the ordinary noise of `dev` it made `nr` worse.
- **The NPU is not used.** No audio library in the Hi3516CV610 or Hi3519DV500
  SDK calls it: it serves the picture. That says nothing of products
  that add networks of their own.

## Size

What an engine adds to a Cortex-A7 program and to its squashfs (xz), by
`bench/size.py`. Open engines count with the maths functions they pull in.
Vendor libraries count whole, including stages we did not use.

<!-- size -->
| What | Code and constants | In a compressed image |
|---|---|---|
| **OpenVQE**, all of it | 42 KB | 29 KB |
| SpeexDSP, fixed point, noise and echo | 85 KB | 72 KB |
| SpeexDSP, float, noise and echo | 74 KB | 50 KB |
| WebRTC NS, NSX, AEC and AECM | 166 KB | 119 KB |
| RNNoise 0.1.1 | 135 KB | 134 KB |
| HiSilicon Hi3516EV200, noise | 48 KB | 22 KB |
| HiSilicon Hi3516EV200, echo | 58 KB | 29 KB |
| Axera, whole library | 182 KB | 92 KB |
| Goke, whole library | 187 KB | 90 KB |
| Rockchip 3A, whole library | 66 KB | 30 KB |
| GTCRN, 16-bit C | 130 KB | 110 KB |
| **OpenVQE**, fixed point, all of it | 44 KB | 31 KB |
| HiSilicon Hi3516CV610 TalkVQE V2, whole library | 305 KB | 159 KB |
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
| **OpenVQE** ² | `src/` | x86-64 | echo and noise reduction together |
| SpeexDSP, float ² | SpeexDSP | x86-64 | echo and noise reduction together |
| WebRTC AEC and NS, float ² | WebRTC, C cores | x86-64 | echo and noise reduction together |
| RNNoise 0.1.1 | RNNoise | x86-64 | defaults |
| GTCRN | GTCRN, ONNX Runtime | x86-64 | defaults |
| GTCRN, 16-bit C | `engines/gtcrn_net.h`, the same weights | x86-64 | defaults |
| HiSilicon Hi3516CV300 | `libhive_ANR.so` 9f0b5196…, `libhive_AEC.so` 1ee8201d…, `libhive_AGC.so` 023fd703… | Hi3516CV300, CPU only | as the Hi3516EV200's |
| HiSilicon Hi3516EV200 | `libhive_ANR.so` 2824cc44…, `libhive_AEC.so` b32b6a22…, `libhive_AGC.so` 85b3a1bc…, `libhive_HPF.so` a63db709… | QEMU | gain: target −3, 24 dB, speed 3 |
| HiSilicon Hi3516CV610, classic | `libvqe_anr.so` 86b797bf…, `libvqe_aec.so` 86e48ccc…, `libvqe_agc.so` 00e4076e…, `libvqe_hpf.so` 38e05843… | QEMU | as the Hi3516EV200's |
| HiSilicon Hi3516CV610, TalkVQE V2 | `libvqe_talkv2.so` f000cdaa… | QEMU | defaults: noise `nr`, echo `aec`, gain `agc` |
| HiSilicon Hi3516CV610, TalkVQE V2 ⁴ | the same | QEMU | defaults: noise `pnr`, echo `aec` and `nr` |
| Goke, one stage ¹ | `libvqe_talkv2.so` 084cb450… | QEMU | `pnr` only |
| XM | `libxmaudio3a.a` 7cf54996… | QEMU | defaults |
| Axera | `libax_audio_3a.so` 0b4ceae9… | QEMU | defaults |
| Rockchip ANR | `libRKAP_ANR.so` 07666054… | RV1109 | defaults |
| Rockchip 3A ² | `libRKAP_3A.so` 8a4f605b… | RV1109 | the SDK's parameter file |
| SigmaStar | `libAPC_LINUX.a` dcb76ccb…, `libAEC_LINUX.a` fb2864b6… | SSC33x | `anr_speed=2` on `tune` |
| Novatek ² | `anr.o` 5e8a42d9…, `aud_aec.o` 164bbc21… | QEMU | `nr_db=25`, `filter_len=1024`, `aec_frame=128` on `tune` |
| Novatek, no leakage estimate ² | the same | QEMU | and `leak_est=0` |
| HiSilicon Hi3516AV300 | `libhive_ANR.so` 2f4edc18…, `libhive_AEC.so` cfa4c590… | Hi3516AV300, CPU only | defaults |
<!-- /engines -->

## What this does not show

- Anyka, Ingenic and Fullhan engines are not measured.
- Automatic scores only: nobody has rated these clips by ear.
- All sound is from public datasets, none from a camera's own microphone.
