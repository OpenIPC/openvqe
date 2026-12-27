/* SPDX-License-Identifier: BSD-3-Clause
 *
 * The plug-in protocol, as one header. An engine is a program:
 *
 *   engine --near mic.wav [--far speaker.wav] --out clean.wav
 *          [--stats stats.json] [--set key=value]...
 *
 * All WAVs are 16-bit mono PCM at one rate. Define OVQ_ENGINE_NAME and the
 * four ovq_* functions below, include this header once, and main() is here.
 * docs/protocol.md has the contract. */
#ifndef OVQ_HOST_H
#define OVQ_HOST_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

typedef struct { const char *kv[64]; int n; char *used; } OvqConfig;

/* A key's value from --set, or `def`. */
static const char *ovq_str(const OvqConfig *c, const char *key, const char *def) {
    size_t k = strlen(key);
    for (int i = c->n - 1; i >= 0; i--)
        if (!strncmp(c->kv[i], key, k) && c->kv[i][k] == '=') {
            c->used[i] = 1;
            return c->kv[i] + k + 1;
        }
    return def;
}
static int ovq_int(const OvqConfig *c, const char *key, int def) {
    const char *s = ovq_str(c, key, NULL);
    return s ? atoi(s) : def;
}

/* What an engine supplies. ovq_create returns NULL when it cannot run at
 * `rate`, and sets *frame to the samples it takes per call. `far` is silence
 * when no --far was given. */
static void *ovq_create(int rate, const OvqConfig *cfg, int *frame);
static int ovq_process(void *st, const int16_t *near, const int16_t *far, int16_t *out);
static void ovq_destroy(void *st);

static uint32_t ovq_u32(const uint8_t *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static int16_t *ovq_wav_read(const char *path, int *rate, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return NULL; }
    uint8_t h[12], fmt[16] = {0};
    int16_t *pcm = NULL;
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) goto bad;
    while (fread(h, 1, 8, f) == 8) {
        uint32_t len = ovq_u32(h + 4);
        if (!memcmp(h, "fmt ", 4) && len >= 16) {
            if (fread(fmt, 1, 16, f) != 16) goto bad;
            fseek(f, (long)(len - 16 + (len & 1)), SEEK_CUR);
        } else if (!memcmp(h, "data", 4)) {
            /* format 1 or extensible, mono, 16 bits */
            if (fmt[2] != 1 || fmt[14] != 16) goto bad;
            pcm = malloc(len ? len : 2);
            if (!pcm) goto bad;
            *n = fread(pcm, 2, len / 2, f);
            *rate = (int)ovq_u32(fmt + 4);
            fclose(f);
            return pcm;
        } else fseek(f, (long)(len + (len & 1)), SEEK_CUR);
    }
bad:
    fprintf(stderr, "%s: not a 16-bit mono PCM WAV\n", path);
    fclose(f);
    return NULL;
}

static int ovq_wav_write(const char *path, int rate, const int16_t *pcm, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return -1; }
    uint32_t bytes = (uint32_t)n * 2, v[] = {bytes + 36, 16, (uint32_t)rate, (uint32_t)rate * 2, bytes};
    uint8_t h[44] = "RIFF....WAVEfmt ....\1\0\1\0........\2\0\20\0data";
    int at[] = {4, 16, 24, 28, 40};
    for (int i = 0; i < 5; i++)
        for (int b = 0; b < 4; b++) h[at[i] + b] = (uint8_t)(v[i] >> 8 * b);
    int ok = fwrite(h, 1, 44, f) == 44 && fwrite(pcm, 2, n, f) == n;
    return fclose(f) || !ok ? -1 : 0;
}

static double ovq_cpu(void) {
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

int main(int argc, char **argv) {
    const char *near_p = NULL, *far_p = NULL, *out_p = NULL, *stats_p = NULL;
    char used[64] = {0};
    OvqConfig cfg = {.n = 0, .used = used};
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!v) { fprintf(stderr, "%s: needs a value\n", a); return 2; }
        i++;
        if (!strcmp(a, "--near")) near_p = v;
        else if (!strcmp(a, "--far")) far_p = v;
        else if (!strcmp(a, "--out")) out_p = v;
        else if (!strcmp(a, "--stats")) stats_p = v;
        else if (!strcmp(a, "--set") && cfg.n < 64) cfg.kv[cfg.n++] = v;
        else { fprintf(stderr, "%s: unknown or too many\n", a); return 2; }
    }
    if (!near_p || !out_p) { fprintf(stderr, "--near and --out are required\n"); return 2; }

    int rate = 0, far_rate = 0, frame = 0;
    size_t n = 0, far_n = 0;
    int16_t *mic = ovq_wav_read(near_p, &rate, &n);
    if (!mic) return 2;
    int16_t *spk = far_p ? ovq_wav_read(far_p, &far_rate, &far_n) : NULL;
    if (far_p && (!spk || far_rate != rate)) { fprintf(stderr, "far: unreadable or another rate\n"); return 2; }

    void *st = ovq_create(rate, &cfg, &frame);
    if (!st || frame <= 0) { fprintf(stderr, OVQ_ENGINE_NAME ": cannot run at %d Hz\n", rate); return 3; }
    for (int i = 0; i < cfg.n; i++)
        if (!used[i]) { fprintf(stderr, OVQ_ENGINE_NAME ": %s: not a setting, or not one used here\n", cfg.kv[i]); return 2; }

    /* whole frames only; the tail is padded and cut again */
    size_t frames = (n + (size_t)frame - 1) / (size_t)frame, total = frames * (size_t)frame;
    int16_t *out = calloc(total + 1, 2), *a = calloc((size_t)frame, 2), *b = calloc((size_t)frame, 2);
    if (!out || !a || !b) return 1;
    double worst = 0, t0 = ovq_cpu(), last = t0;
    for (size_t i = 0; i < frames; i++) {
        size_t o = i * (size_t)frame;
        memset(a, 0, (size_t)frame * 2);
        memset(b, 0, (size_t)frame * 2);
        memcpy(a, mic + o, (n - o < (size_t)frame ? n - o : (size_t)frame) * 2);
        if (o < far_n) memcpy(b, spk + o, (far_n - o < (size_t)frame ? far_n - o : (size_t)frame) * 2);
        int r = ovq_process(st, a, b, out + o);
        if (r) { fprintf(stderr, OVQ_ENGINE_NAME ": frame %zu failed: %d\n", i, r); return 4; }
        double now = ovq_cpu();
        if (now - last > worst) worst = now - last;
        last = now;
    }
    double cpu = last - t0, secs = (double)n / rate;
    ovq_destroy(st);
    if (ovq_wav_write(out_p, rate, out, n)) return 1;
    if (stats_p) {
        struct rusage ru;
        getrusage(RUSAGE_SELF, &ru);
        FILE *f = fopen(stats_p, "w");
        if (!f) { perror(stats_p); return 1; }
        fprintf(f, "{\"engine\":\"%s\",\"rate\":%d,\"frame\":%d,\"seconds\":%.3f,"
                "\"cpu_s\":%.6f,\"cpu_pct\":%.4f,\"worst_frame_ms\":%.4f,\"max_rss_kb\":%ld}\n",
                OVQ_ENGINE_NAME, rate, frame, secs, cpu, secs > 0 ? 100 * cpu / secs : 0, worst * 1e3, ru.ru_maxrss);
        fclose(f);
    }
    free(mic); free(spk); free(out); free(a); free(b);
    return 0;
}
#endif
