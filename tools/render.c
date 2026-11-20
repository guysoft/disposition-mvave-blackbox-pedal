/* SPDX-License-Identifier: GPL-3.0-only */
#include "granular.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static dp_engine engine;

static void le16(FILE *file, uint32_t value)
{
    fputc((int)(value & 255u), file);
    fputc((int)((value >> 8) & 255u), file);
}

static void le32(FILE *file, uint32_t value)
{
    le16(file, value);
    le16(file, value >> 16);
}

static void wav_header(FILE *file, uint32_t frames)
{
    fwrite("RIFF", 1, 4, file); le32(file, 36u + frames * 2u);
    fwrite("WAVEfmt ", 1, 8, file); le32(file, 16);
    le16(file, 1); le16(file, 1); le32(file, DP_SAMPLE_RATE);
    le32(file, DP_SAMPLE_RATE * 2u); le16(file, 2); le16(file, 16);
    fwrite("data", 1, 4, file); le32(file, frames * 2u);
}

static float source(uint32_t frame)
{
    const float notes[] = {110, 164.8138f, 220, 261.6256f};
    float time = (float)frame / DP_SAMPLE_RATE;
    uint32_t note = (uint32_t)(time * 4);
    float age = time - (float)note / 4;
    float phase = 6.28318530718f * notes[note % 4u] * age;
    return 0.45f * expf(-age * 12) * (sinf(phase) + 0.25f * sinf(phase * 3));
}

static void snapshot(FILE *file, uint32_t frame, int comma)
{
    float peaks[DP_WAVE_BINS];
    dp_waveform(&engine, peaks);
    fprintf(file, "%s{\"t\":%.6f,\"frozen\":%s,\"write\":%.9f,"
        "\"valid\":%u,\"position\":%.9f,\"dropped\":%u,\"wave\":[",
        comma ? "," : "", (double)frame / DP_SAMPLE_RATE,
        engine.frozen ? "true" : "false",
        engine.valid < DP_BUFFER_FRAMES ? 1.0 : (double)engine.write / DP_BUFFER_FRAMES,
        engine.valid, (double)engine.params.position, engine.dropped);
    for (uint32_t i = 0; i < DP_WAVE_BINS; i++)
        fprintf(file, "%s%.4f", i ? "," : "", (double)peaks[i]);
    fputs("],\"grains\":[", file);
    int first = 1;
    for (uint32_t i = 0; i < DP_MAX_GRAINS; i++) {
        const dp_grain *g = &engine.grains[i];
        if (!g->active) continue;
        fprintf(file, "%s{\"id\":%u,\"position\":%.9f,\"rate\":%.3f,"
            "\"envelope\":%.4f,\"age\":%u,\"duration\":%u}",
            first ? "" : ",", g->id, (double)g->position / engine.valid,
            (double)g->rate, (double)dp_grain_envelope(g), g->age, g->duration);
        first = 0;
    }
    fputs("]}", file);
}

int main(int argc, char **argv)
{
    if (argc != 5) {
        fprintf(stderr, "usage: %s audio.wav scene.json stretch|reverse|sparse seconds\n", argv[0]);
        return 2;
    }
    char *end;
    double seconds = strtod(argv[4], &end);
    if (*end || !isfinite(seconds) || seconds < 3 || seconds > 30 ||
        (strcmp(argv[3], "stretch") && strcmp(argv[3], "reverse") &&
         strcmp(argv[3], "sparse")) || !strcmp(argv[1], argv[2])) {
        fputs("invalid scene, duration (3..30 seconds), or identical output paths\n", stderr);
        return 2;
    }
    dp_init(&engine);
    dp_params p = engine.params;
    if (!strcmp(argv[3], "reverse")) { p.rate = -0.5f; p.scan = -0.1f; }
    if (!strcmp(argv[3], "sparse")) { p.size_ms = 180; p.density = 5; p.spray_ms = 350; }
    dp_set_params(&engine, p);
    FILE *wav = fopen(argv[1], "wb");
    if (!wav) { perror(argv[1]); return 1; }
    FILE *json = fopen(argv[2], "w");
    if (!json) { perror(argv[2]); fclose(wav); return 1; }
    uint32_t total = (uint32_t)(seconds * DP_SAMPLE_RATE);
    wav_header(wav, total);
    fprintf(json, "{\"version\":1,\"sampleRate\":%u,\"duration\":%.6f,"
        "\"scene\":\"%s\",\"syntheticInput\":true,\"maxGrains\":%u,"
        "\"telemetryHz\":20,\"params\":{\"size\":%.2f,\"density\":%.2f,"
        "\"spray\":%.2f,\"rate\":%.2f,\"scan\":%.2f,\"mix\":%.2f},\"frames\":[",
        DP_SAMPLE_RATE, (double)total / DP_SAMPLE_RATE, argv[3], DP_MAX_GRAINS,
        (double)p.size_ms, (double)p.density, (double)p.spray_ms,
        (double)p.rate, (double)p.scan, (double)p.mix);
    snapshot(json, 0, 0);
    uint32_t tick = 1, last_snapshot = 0;
    for (uint32_t i = 0; i < total; i++) {
        if (i == DP_BUFFER_FRAMES) dp_freeze(&engine, 1);
        float in = i < DP_BUFFER_FRAMES ? source(i) : 0;
        float out = dp_process(&engine, in);
        le16(wav, (uint16_t)(int16_t)lrintf(out * 32767));
        if (i + 1u >= (uint32_t)((uint64_t)tick * DP_SAMPLE_RATE / 20u)) {
            snapshot(json, i + 1u, 1);
            last_snapshot = i + 1u;
            tick++;
        }
    }
    if (last_snapshot != total) snapshot(json, total, 1);
    fputs("]}\n", json);
    int failed = ferror(wav) || ferror(json);
    if (fclose(wav)) failed = 1;
    if (fclose(json)) failed = 1;
    if (failed) { fputs("failed writing render outputs\n", stderr); return 1; }
    printf("Rendered %s: %.2fs, %u grain slots, %u rejected births\n",
           argv[3], seconds, DP_MAX_GRAINS, engine.dropped);
    return 0;
}
