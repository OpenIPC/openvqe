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

## Clicks that come back

A camera's sensor, a radio or a power supply that wakes and sleeps to a clock
puts clicks into the microphone's wiring, tens of them a second. `click` adds
such a train to speech at −26 dBFS in a room 25 dB below it. The clicks are
made up, by a generator seeded with the clip's number: two in a period of 33 to
125 ms, unevenly spaced, 8 % apart in size. In half the clips the level jumps
and drifts back, as through a coupling capacitor of 5 to 40 Hz; in the other
half a tick of 1 to 5 kHz rings out within a millisecond or two. The jump is 6 dB over the
talker's RMS in `soft` and 18 dB in `loud`.

`click_db` is how much quieter the clicks in the pauses got, above 300 Hz and
against the talker, from 2 s into the clip: the median over a clip's clicks.
The other scores are those of noise reduction, over the whole clip.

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

`start` begins where the speaker does, with an engine that has heard nothing.
`echo` is echo alone, and `erle_2`, `erle_4` and `erle_8` are what was removed
in seconds 0 to 2, 2 to 4 and 4 to 8. In `talk-ser0` and `talk-ser10` somebody
talks over the echo from the first word, and the first 4 s are scored. `turns` is
8 s of echo, 4 s of the talker alone, then 4 s of both, which are scored.

`drift` resamples the reference by ±200 ppm, as when the speaker and the
microphone have a crystal each. At most 15 s of the recording plays twice, so the
drift adds up to 6 ms; `erle` is over the middle
third, and the last third has a talker 10 dB above the echo.

`kept` is the talker's level in the output against the input. An engine that
mutes the talker shows there first.

In both the delay is taken out as in `aligned`, so an engine that cannot find
it is not marked down twice; `echo-raw` is `echo` with the delay left in.

## High-pass and gain control

`hpf` adds hum and handling noise, 15 to 60 Hz and as loud as the speech, and
compares two bands before and after: `rumble_db`, 20 to 80 Hz, and `speech_db`,
300 to 1000 Hz.

`agc` puts a talker 25 dB over a steady room at −46, −36, −26 and −16 dBFS, and
in `shout` goes from −40 to −12. Each clip plays twice and only the second time
is scored, after the gain has had some ten seconds. `level` is RMS over the
parts with speech, `room_db` how much closer the pauses came to the speech (the
pumping one hears), `clipped` the share of samples at full scale in per cent.
Engines aim for different levels, so compare how much `level` moves.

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
