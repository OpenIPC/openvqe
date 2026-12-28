# Specification

What OpenVQE has to do, and the command that shows whether it does. A
requirement without a command is not one.

**Everything runs from files.** No result may depend on a live microphone,
speaker or room. A figure is published only if its inputs, settings and script
are in this repository; the exception, vendor libraries, is marked in the table
of engines.

## What it is

| | |
|---|---|
| Interface | C99, `include/openvqe.h`; the caller gives the memory, nothing is allocated |
| Input | one microphone, one speaker reference, 16-bit mono, 8, 16, 32 or 48 kHz |
| Block | 8 ms; the output is one block later than the input, 2 ms more for each of noise reduction, gain control and a rate over 16 kHz |
| Targets | `src/openvqe.c` for processors with floating point, Cortex-A7 and up; `src/fixed.c`, the same interface in integers, for ARM926, ARM1176 and MIPS without it |
| Licence | BSD-3-Clause; written from papers and open code, nothing from a vendor binary |

## Requirements

"Reference" is the engine in HiSilicon's Hi3516EV200 SDK, the best documented
one we had to replace. It is not HiSilicon's newest: how OpenVQE stands against
the Hi3516CV610's is in [results.md](results.md#hisilicon-by-generation).
"Not worse" means the 95 % interval of the clip by clip difference
(`bench/compare.py`) includes zero or favours us.

| | Requirement | Shown by | Now |
|---|---|---|---|
| E1 | Echo removed and echo rating not worse than the reference, raw and aligned | `reproduce.sh openvqe` | met |
| E2 | Talker ESTOI not worse than the reference at 0 and 10 dB | the same | met |
| E3 | Raw within 1 dB of aligned: it finds the delay, up to 600 ms | the same | met |
| E4 | Follows a delay that changes | `ctest -R engine` | met |
| E5 | Echo removed, aligned, not worse than any vendor's, noise reduction on in all | the same as E1 | met: HiSilicon's TalkVQE V2 (Hi3516CV610) and Rockchip remove 2 dB more on average, inside the error of 16 clips; ahead of the others |
| E6 | Playback from the first sample is not learnt as background noise, and silence does not move the delay | `ctest -R engine` | met |
| E7 | Echo that follows the speaker only in loudness goes, and a talker who then speaks over it stays | `ctest -R overdriven` | met |
| N1 | DNSMOS overall and ESTOI not worse than the reference, at every level | `reproduce.sh openvqe` | met: ESTOI is 0.005 to 0.013 higher, DNSMOS higher or level |
| N2 | Words lost to a recogniser not above the reference's | `bench/wer.py` | not shown: 1.6 points above it at 5 dB, 0.3 below at −5 dB, both within the error of 32 clips |
| N3 | Clicks that come back get 20 dB quieter, the talker's ESTOI is not worse than untouched, and sound without them passes bit for bit | `reproduce.sh openvqe`, `ctest -R fixed-same` | met: 33 and 40 dB on average |
| C1 | CPU for noise not above the reference's on a Hi3516EV300 | `bench/cpu.py` | met: 1.1 against 1.8 % |
| C2 | CPU for echo not above the reference's on a Hi3516EV300 | the same | met: 4.5 against 7.6 % |
| S1 | Smaller in a compressed image than the reference's noise and echo libraries | `bench/size.py` | met: 35 KB with everything, against 51 KB |
| R1 | Silence, full scale and a missing reference do no harm | `ctest -R engine` | met |
| R2 | Builds and passes on x86-64, Cortex-A7, ARM926 and MIPS | CI | met |
| P1 | A clean clone gives the published scores | `reproduce.sh`, in CI | met |
| P2 | The results page is what `results/` says | `report.py --check`, in CI | met |
| F1 | High-pass takes off 20–80 Hz not less than the reference's, and leaves 300–1000 Hz within 0.1 dB | `reproduce.sh openvqe`, `ctest -R highpass` | met: 18.0 against 11.0 dB |
| F2 | Gain control holds a steady talker's level closer than the reference's from −36 to −16 dBFS, brings the room up no more, ESTOI not worse | `reproduce.sh openvqe` | met: within 0.1 against 0.6 dB; just after a shout it is further off, 3.0 against 1.5 dB |
| F5 | No sample over −1 dBFS, from a shout after silence either; neither a pause nor clicks bring up the room | `ctest -R 'level\|room'` | met |
| C3 | CPU for gain not above the reference's on a Hi3516EV300 | `bench/cpu.py` | met: 1.2 against 1.9 % |
| F3 | Fixed-point build: the same samples on every target | `ctest -R fixed-same` | met: x86-64, Cortex-A7, ARM926, MIPS |
| F6 | Its scores not worse than the reference's, as in E1, E2 and N1 | `reproduce.sh openvqe-fixed` | met |
| C4 | Its CPU not above SpeexDSP's in fixed point | `bench/cpu.py`, on a Hi3516CV300's ARM926 | met: 4.8 against 5.3 % for noise, 21.4 against 23.9 % for echo |
| F4 | 32 and 48 kHz: the tests of the other rates pass; above 8 kHz noise, echo and clicks go down, and with nothing to do the input comes back | `ctest -R 'engine\|fixed'` | met; no engine is scored there, the clips are 16 kHz |
| E8 | Echo removed in the first 2 s, 2 to 4 and 4 to 8 s not less than the reference's | `reproduce.sh openvqe` | met: 10.0, 16.5 and 17.6 dB against 6.2, 6.0 and 6.2. SigmaStar is 2.8 dB better in the first 2 s |
| E10 | Where the microphone does not hear the speaker, a talker passes untouched after a second of it | `ctest -R unheard` | met |
| E9 | A clock 200 ppm off costs at most 2 dB of the echo removed, and the talker's ESTOI is not worse than the reference's | the same | met: 1.5 dB at the most, 1.8 in fixed point |
| M1 | Scores for the whole chain at once | | not written |

## How a change is judged

1. Choose settings on `dev`. `bench/tune.json` holds the ones tried:
   `bench.py --registry bench/tune.json --split dev`. Its `openvqe_tune` build
   reads constants from the environment; it rounds a few samples in a hundred
   thousand differently from the release build, by one step.
2. Freeze them, then score `test` once and replace the engine's rows with
   `bench/report.py --add`.
3. Never choose anything by looking at `test`.

The engine has been scored on `test` three times. The second time followed four bug
fixes from code review, one with a constant (`LOWB`) chosen on `dev`. On `dev`
they took off 0.5 dB more echo but cost 0.2 of echo rating: the engine used to
take early echo for background noise and leave it in as a steady hiss, which
AECMOS rates above a quieter, less even remainder.

The third time followed a new noise gain and a faster FFT and gain loop. On
`dev` the log-spectral gain in place of Wiener's, with a speech prior of 10 dB
instead of 15, gave 0.015 to 0.021 more ESTOI at 16 kHz, with DNSMOS higher or
at most 0.02 lower. Each does part of it: `ns LSA=0` and `ns PRIOR=31.6` in
`bench/tune.json`.

Gain control and high-pass were scored on `test` once. On `dev` a slow, even
measure of the talker's level (0.8 s) held it best and moved the room least;
one quicker to follow a louder voice sat 3 dB under its target. The Hi3516EV200
engine's speed and target were chosen on `dev` too, the best of six.

Following a drifting clock (`FORGET`, 0.0002 to 0.008) was chosen on `dev`: 2 to 3 dB
more removed at 200 ppm, 0.3 more of echo rating without drift (0.1 on `test`), and no loss of the talker's
ESTOI beyond 0.005. 0.015 removed a little more and cost a little more of the talker.

Starting on a guessed delay was chosen on `dev`, with how hard to push in the first second (`EARLY`): ten times harder whatever
the filter found removed 3 dB more there and took 0.016 of ESTOI off a talker 10 dB above the echo; going by how well the
filter's estimate fits, 1.5 dB for 0.006.

Taking out clicks (`src/click.h`) was chosen on `dev`, on 12 clips, and scored on `test` once.
How far a click has to stand over its surroundings (`CLKT`, `CLKQ`) trades clicks missed under speech
against speech taken for one: 12 in place of 16 cost up to 3 dB of SI-SDR. How long it may ring
(`CLKA`) was also looked at on recordings of two cameras, which are not in this repository.
After scoring, a buzz like a saw's teeth was found to be taken for clicks and driven to full scale; it is now
left alone (`ctest -R fixed-same`). In review the speaker was found to reach the echo canceller 2 ms before
the microphone, which hid echoes near the end of the search for seconds; both now wait alike (`ctest -R ticking`).
Neither changed a click or noise output; echo with noise reduction was scored again.

Until December 2026 the fixed-point build dropped one bin, at a quarter of the sample rate: -(-32768) does
not fit in 16 bits. All its scores were taken again after the fix.

Over 16 kHz clicks are cut at the full rate, before the bands part. Cut below 8 kHz
only, 20 to 50 % of loud ones were missed, as the filter that parts the bands
smears a click over 2 ms. Smooth bumps longer than 0.2 ms and less than some 40 dB
over the hiss are left, sooner at 48 kHz than at 16.

Gain control first took any block 6 dB over the noise for speech, and clicks that
were left brought up a quiet room by all the gain there is: 20 dB in
`ctest -R room`. On the gain clips of `dev` 97 % of the speech is in runs of 40 ms
or more, and in two cameras' recordings no click lasted over 16, so it now takes
40 ms to be speech. `test` was scored once after that: levels moved by 0.2 dB at
the most. Any sound that lasts is speech to it, a machine's too: a 3D printer went
up by all the gain there is in some three minutes.

The fixed-point engine was held against the floating-point one on `dev` until no
score differed beyond the error, then scored on `test` once.

`dev` and `test` share no recording. Where `test` was looked at before a rule
existed here, the page says which split a setting came from.
