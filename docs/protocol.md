# Engine protocol

    engine --near mic.wav [--far speaker.wav] --out clean.wav
           [--stats stats.json] [--set key=value]...

- WAVs are 16-bit mono PCM, all at one rate. `--far` is what the loudspeaker
  played; without it the engine gets silence.
- The output has as many samples as `near`. It is written as it streams: an
  engine's delay stays in it, and the bench measures and removes it.
- Exit 0 on success, 3 when the engine cannot run at this rate (the case is
  skipped), anything else on failure.
- `--set` is the engine's own configuration. Its source lists the keys.
  A key the engine did not read is an error (exit 2), so a typo cannot pass for
  a result.
- `--stats` gets `engine`, `rate`, `frame` (samples per call), `seconds` of
  audio, `cpu_s` spent processing, `cpu_pct`, `worst_frame_ms`, `max_rss_kb`.

In C, `engines/ovq_host.h` does all of this: define `OVQ_ENGINE_NAME`, include
it, and write `ovq_create`, `ovq_process` and `ovq_destroy`.
`engines/passthrough.c` is the smallest example.

## Registry

`bench/engines.json` maps a name to a command and to its settings for each
task. Leave a task out if the engine does not do it. `{root}`, `{build}` and
`{python}` are filled in. `bench.py --registry other.json` adds more engines,
which can be wrappers around `qemu-arm` or `ssh`.

CPU figures count only on the target. Emulated ones mean nothing.
