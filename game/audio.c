/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - sound output, see audio.h. What is heard when is decided in engine/; the rules for distance, tunnels
 * and stereo are the original's (0x452f80, 0x454140), surround, filters and resampling are new. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio.h"
#include "data.h"

#define MAX_OUT 8
#define CHANNELS 64
#define PI 3.14159265f

typedef struct { char path[96]; float *s; int n, rate; } sample;       /* s[-1] .. s[n + 2] are readable */
typedef struct {
    int live, sound, loop, mode, heard, fresh, pitched;
    float volume, pan, ratio, range, pos[3], vel[3];
    double at;
    float gain[MAX_OUT], want[MAX_OUT], step, want_step, dull, low;    /* dull: 0 = clear .. 1 = muffled */
} voice;

static sample g_sample[512];
static int g_nsample;
static voice g_voice[CHANNELS];
static CRITICAL_SECTION g_lock;
static int g_started, g_quit_now, g_held, g_echo, g_out = 2, g_rate = 48000;
static float g_ear[3], g_moves[3], g_right[3] = {1, 0, 0}, g_fwd[3] = {0, 0, 1}, g_effects = 0.8f, g_tunes = 0.5f, g_fade;
static float g_angle[MAX_OUT] = {-30, 30};               /* where the speakers stand; 999 = bass */
static char g_kind[16];
static HANDLE g_thread;

/* ---- files ---- */
static uint32_t u32(const uint8_t *b) { return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24; }

static const uint8_t *wav(const uint8_t *b, size_t size, int *channels, int *rate, int *bits, size_t *n)
{
    size_t o = 12;
    *channels = 0;
    if (size < 44 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4))
        return NULL;
    while (o + 8 <= size) {
        size_t len = u32(b + o + 4);
        if (!memcmp(b + o, "fmt ", 4) && o + 24 <= size) {
            if ((b[o + 8] | b[o + 9] << 8) != 1)
                return NULL;
            *channels = b[o + 10] | b[o + 11] << 8, *rate = (int)u32(b + o + 12), *bits = b[o + 22] | b[o + 23] << 8;
        } else if (!memcmp(b + o, "data", 4)) {
            *n = len < size - o - 8 ? len : size - o - 8;
            return (*channels == 1 || *channels == 2) && *rate > 1000 && (*bits == 8 || *bits == 16) ? b + o + 8 : NULL;
        }
        o += 8 + len + (len & 1);
    }
    return NULL;
}

int audio_load(const char *path)
{
    size_t size, n;
    uint8_t *b;
    const uint8_t *d;
    int i, ch, rate, bits, count;
    sample *s = &g_sample[g_nsample];
    float *f;
    for (i = 0; i < g_nsample; i++)
        if (!_stricmp(g_sample[i].path, path))
            return i;
    if (g_nsample == 512 || (b = n2d_load(path, &size)) == NULL)
        return -1;
    d = wav(b, size, &ch, &rate, &bits, &n);
    count = d ? (int)(n / (size_t)(ch * bits / 8)) : 0;
    if (count < 2 || (f = calloc((size_t)count + 4, sizeof *f)) == NULL) {
        free(b);
        return -1;
    }
    for (i = 0; i < count; i++)
        f[i + 1] = bits == 8 ? (d[i * ch] - 128) / 128.0f : (int16_t)(d[2 * i * ch] | d[2 * i * ch + 1] << 8) / 32768.0f;
    free(b);
    f[0] = f[count], f[count + 1] = f[1], f[count + 2] = f[2];         /* loops go round smoothly */
    snprintf(s->path, sizeof s->path, "%s", path);
    s->s = f + 1, s->n = count, s->rate = rate;
    return g_nsample++;
}

/* ---- channels ---- */
#define ENTER if (g_started) EnterCriticalSection(&g_lock)
#define LEAVE if (g_started) LeaveCriticalSection(&g_lock)
static voice *of(int ch) { static voice none; return ch >= 0 && ch < CHANNELS ? &g_voice[ch] : &none; }

static int g_played;
int audio_busy(int *played)
{
    int i, n = 0;
    for (i = 0; i < CHANNELS; i++)
        n += g_voice[i].live != 0;
    *played = g_played;
    return n;
}

int audio_play(int sound, int loop, int mode, float volume)
{
    int i, got = -1;
    if (sound < 0 || sound >= g_nsample)
        return -1;
    ENTER;
    for (i = 0; i < CHANNELS && got < 0; i++)
        if (!g_voice[i].live) {
            voice *v = &g_voice[i];
            memset(v, 0, sizeof *v);
            v->live = v->fresh = 1, v->sound = sound, v->loop = loop, v->mode = mode, v->volume = volume;
            v->ratio = 1, v->range = 2;
            got = i;
        }
    g_played += got >= 0;
    LEAVE;
    return got;
}

void audio_stop(int ch)                                  /* fades out in the mixer, so that it does not click */
{
    voice *v = of(ch);
    ENTER;
    if (v->live == 1)
        v->live = 2, memset(v->want, 0, sizeof v->want);
    LEAVE;
}
void audio_volume(int ch, float x) { of(ch)->volume = x; }
void audio_pan(int ch, float x) { of(ch)->pan = x; }
void audio_pitch(int ch, float x) { of(ch)->ratio = x, of(ch)->pitched = 1; }
void audio_range(int ch, float x) { of(ch)->range = x; }
void audio_mode(int ch, int mode) { of(ch)->mode = mode; }
void audio_place(int ch, const float *pos, const float *vel) { memcpy(of(ch)->pos, pos, 12), memcpy(of(ch)->vel, vel, 12); }
void audio_listener(const float *pos, const float *right, const float *fwd, const float *vel)
{
    memcpy(g_ear, pos, 12), memcpy(g_right, right, 12), memcpy(g_fwd, fwd, 12), memcpy(g_moves, vel, 12);
}
void audio_silence(void)
{
    int i;
    for (i = 0; i < CHANNELS; i++)
        audio_stop(i);
    audio_echo(0);
}
void audio_pause(int on) { g_held = on; }

static float one(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }

static void sides(float *g, float left, float right)     /* sounds without a place: front, and softer around */
{
    int i;
    for (i = 0; i < g_out; i++)
        g[i] = g_angle[i] == 999 || g_angle[i] == 0 ? 0 : (g_angle[i] < 0 ? left : right) * (fabsf(g_angle[i]) < 60 ? 1 : 0.4f);
}

static void around(float *g, float angle, float v)       /* between the two speakers next to the direction, equal power */
{
    int i, a = -1, b = -1;
    float below = 1e9f, above = 1e9f, t;
    for (i = 0; i < g_out; i++) {
        float d;
        if (g_angle[i] == 999)
            continue;
        d = fmodf(g_angle[i] - angle + 720, 360);
        if (d < above)
            above = d, b = i;
        d = fmodf(angle - g_angle[i] + 720, 360);
        if (d < below)
            below = d, a = i;
    }
    memset(g, 0, sizeof(float) * MAX_OUT);
    if (a < 0 || b < 0)
        return;
    if (a == b) {
        g[a] = v;
        return;
    }
    t = below / (below + above) * PI / 2;
    g[a] = v * cosf(t), g[b] = v * sinf(t);
}

void audio_update(void)
{
    int i, k;
    ENTER;
    for (i = 0; i < CHANNELS; i++) {
        voice *v = &g_voice[i];
        const sample *s = &g_sample[v->sound];
        float vol, doppler = 1, want[MAX_OUT] = {0};
        if (v->live != 1)
            continue;
        if (v->mode == AUDIO_PLACED) {
            float d[3], r = 0, side = 0, ahead = 0, from = 0, to = 0;
            for (k = 0; k < 3; k++) {
                d[k] = (v->pos[k] - g_ear[k]) * 0.1f, r += d[k] * d[k], side += d[k] * g_right[k], ahead += d[k] * g_fwd[k];
                from += d[k] * v->vel[k], to += d[k] * g_moves[k];
            }
            r = sqrtf(r) + 1e-4f, side /= r, ahead /= r;
            from = fmaxf(-200, fminf(from / (r + 1), 200)), to = fmaxf(-200, fminf(to / (r + 1), 200));   /* softer very close by */
            doppler = (331.6f + to) / (331.6f + from);
            vol = one(v->volume * one(v->range / r));
            if (g_out == 2) {                            /* the original's law, and duller from behind */
                want[0] = vol * (0.15f + 0.85f * one(1 - side)), want[1] = vol * (0.15f + 0.85f * one(1 + side));
                v->dull = one(0.35f * one(-ahead) + r / 400);
            } else {
                float near_ = one(1 - r / 4), all[MAX_OUT];         /* close by: from everywhere */
                around(want, atan2f(side, ahead) * 180 / PI, vol);
                sides(all, vol * 0.6f, vol * 0.6f);
                for (k = 0; k < g_out; k++)
                    want[k] += (all[k] - want[k]) * near_;
                v->dull = one(r / 400);
            }
        } else {
            vol = one(v->volume);
            sides(want, vol * one(1 - v->pan), vol * one(1 + v->pan));
            v->dull = 0;
        }
        memcpy(v->want, want, sizeof want);
        v->want_step = v->ratio * doppler * (v->pitched ? 22050 : s->rate) / g_rate;    /* the original takes 22050 for every file */
        if (!(v->want_step >= 0 && v->want_step < 16))
            v->want_step = 1;
        if (v->fresh)
            v->step = v->want_step, v->fresh = 0;
        v->heard = 1;
    }
    LEAVE;
}

static float g_tail[2][16384];                           /* echo, 0x454140: delays 2047, 1700 and 1500 samples at 22050 */
static int g_tail_at;
void audio_echo(int on)
{
    ENTER;
    if (on && !g_echo)
        memset(g_tail, 0, sizeof g_tail);
    g_echo = on;
    LEAVE;
}

/* ---- music: WAV files are mapped; other kinds (MP3, WMA, M4A, FLAC) Windows decodes in a thread of their own ---- */
static struct { HANDLE file, map, worker; const uint8_t *view, *d; uint8_t *own; int ch, rate, bits; volatile size_t n; double at; volatile int over, done, stop; } g_song;
static char g_list[64][260];
static int g_nlist, g_last = -1, g_bad;                  /* bad: so many tries in a row failed */
static char g_decode[260];

int audio_media(void)                                    /* Media Foundation: missing on the N editions of Windows */
{
    static int there = -1;
    if (there < 0)
        there = LoadLibraryA("mfplat.dll") != NULL && LoadLibraryA("mfreadwrite.dll") != NULL;
    return there;
}

static DWORD WINAPI decoder(void *unused)                /* g_song.d grows; n frames are ready */
{
    WCHAR w[260];
    IMFSourceReader *r = NULL;
    IMFMediaType *t = NULL;
    PROPVARIANT v;
    UINT32 rate = 0, ch = 0;
    size_t most = 0;
    (void)unused;
    if (!audio_media()) {                                /* its imports are loaded late: never touch them without it */
        g_song.done = 1;
        return 0;
    }
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION, MFSTARTUP_LITE);
    MultiByteToWideChar(CP_ACP, 0, g_decode, -1, w, 260);
    if (SUCCEEDED(MFCreateSourceReaderFromURL(w, NULL, &r))) {
        IMFSourceReader_SetStreamSelection(r, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
        IMFSourceReader_SetStreamSelection(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
    }
    if (r) {                                             /* 16-bit PCM wanted; then asked what the decoder agreed to */
        IMFMediaType *want = NULL;
        if (SUCCEEDED(MFCreateMediaType(&want))) {
            IMFMediaType_SetGUID(want, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
            IMFMediaType_SetGUID(want, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
            IMFMediaType_SetUINT32(want, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            IMFSourceReader_SetCurrentMediaType(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, want);
            IMFMediaType_Release(want);
        }
        if (SUCCEEDED(IMFSourceReader_GetCurrentMediaType(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &t))) {
            IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
            IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_NUM_CHANNELS, &ch);
            IMFMediaType_Release(t);
        }
        PropVariantInit(&v);
        if (rate && ch >= 1 && ch <= 8 && SUCCEEDED(IMFSourceReader_GetPresentationAttribute(r, (DWORD)MF_SOURCE_READER_MEDIASOURCE, &MF_PD_DURATION, &v)))
            most = (size_t)(v.uhVal.QuadPart / 10000000.0 * rate) + rate;      /* frames, a second to spare */
        PropVariantClear(&v);
    }
    if (most && most < (size_t)rate * 3600 && (g_song.own = malloc(most * ch * 2)) != NULL) {
        size_t have = 0;
        g_song.ch = (int)ch, g_song.rate = (int)rate, g_song.bits = 16;
        g_song.d = g_song.own;
        while (!g_song.stop) {
            DWORD flags = 0, len = 0;
            IMFSample *smp = NULL;
            IMFMediaBuffer *b = NULL;
            BYTE *at;
            if (FAILED(IMFSourceReader_ReadSample(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, NULL, &smp)) || flags & MF_SOURCE_READERF_ENDOFSTREAM) {
                if (smp)
                    IMFSample_Release(smp);
                break;
            }
            if (!smp)
                continue;
            if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(smp, &b)) && SUCCEEDED(IMFMediaBuffer_Lock(b, &at, NULL, &len))) {
                size_t frames = len / (ch * 2);
                frames = have + frames > most ? most - have : frames;
                memcpy(g_song.own + have * ch * 2, at, frames * ch * 2);
                have += frames;
                IMFMediaBuffer_Unlock(b);
                g_song.n = have;                         /* the mixer may play so far */
            }
            if (b)
                IMFMediaBuffer_Release(b);
            IMFSample_Release(smp);
        }
    }
    if (r)
        IMFSourceReader_Release(r);
    MFShutdown();
    CoUninitialize();
    g_song.done = 1;
    return 0;
}

static void song_close(void)
{
    if (g_song.worker) {
        g_song.stop = 1;
        WaitForSingleObject(g_song.worker, INFINITE);
        CloseHandle(g_song.worker);
    }
    ENTER;
    if (g_song.view)
        UnmapViewOfFile(g_song.view);
    if (g_song.map)
        CloseHandle(g_song.map);
    if (g_song.file && g_song.file != INVALID_HANDLE_VALUE)
        CloseHandle(g_song.file);
    free(g_song.own);
    memset((void *)&g_song, 0, sizeof g_song);
    LEAVE;
}

void audio_music(const char *const *files, int n)
{
    int i;
    song_close();
    for (g_nlist = 0, i = 0; files && i < n && g_nlist < 64; i++)
        snprintf(g_list[g_nlist++], sizeof *g_list, "%s", files[i]);
    g_last = -1, g_bad = 0;
}

void audio_music_step(void)
{
    LARGE_INTEGER size;
    const char *path, *dot;
    int i;
    if (!g_nlist || (g_song.d && !g_song.over) || (g_song.worker && !g_song.done) || g_tunes <= 0)
        return;
    if (g_song.over)
        g_bad = 0;                                       /* one was played to its end */
    song_close();
    if (g_bad > 2 * g_nlist + 2) {                       /* nothing can be played: do not try every frame */
        g_nlist = 0;
        return;
    }
    do
        i = rand() % g_nlist;
    while (g_nlist > 1 && i == g_last);
    g_last = i, path = g_list[i];
    dot = strrchr(path, '.');
    if (dot && !_stricmp(dot, ".wav")) {
        ENTER;
        g_song.file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (g_song.file != INVALID_HANDLE_VALUE && GetFileSizeEx(g_song.file, &size)
            && (g_song.map = CreateFileMappingA(g_song.file, NULL, PAGE_READONLY, 0, 0, NULL)) != NULL
            && (g_song.view = MapViewOfFile(g_song.map, FILE_MAP_READ, 0, 0, 0)) != NULL) {
            size_t bytes = 0;
            if ((g_song.d = wav(g_song.view, (size_t)size.QuadPart, &g_song.ch, &g_song.rate, &g_song.bits, &bytes)) != NULL)
                g_song.n = bytes / (size_t)(g_song.ch * g_song.bits / 8), g_song.done = 1;
        }
        LEAVE;
        g_bad = g_song.d ? 0 : g_bad + 1;
        if (!g_song.d)
            song_close();
        return;
    }
    snprintf(g_decode, sizeof g_decode, "%s", path);
    g_song.worker = CreateThread(NULL, 0, decoder, NULL, 0, NULL);
    g_bad++;                                             /* until it plays */
}

static float song_sample(size_t i, int side)
{
    const uint8_t *d = g_song.d + (i * (size_t)g_song.ch + (size_t)(g_song.ch == 2 ? side : 0)) * (size_t)(g_song.bits / 8);
    return g_song.bits == 8 ? (d[0] - 128) / 128.0f : (int16_t)(d[0] | d[1] << 8) / 32768.0f;
}

void audio_levels(int effects, int music)                /* squared: even steps for the ear */
{
    g_effects = effects * effects / 1e4f, g_tunes = music * music / 1e4f;
}

/* ---- the sound of a video, heard whatever else is held; the music steps back ---- */
static struct { const uint8_t *d; size_t n; int ch, bits; double at, step; } g_film;
static float g_back = 1;

void audio_clip(const void *pcm, size_t n, int channels, int rate, int bits)
{
    ENTER;
    memset(&g_film, 0, sizeof g_film);
    if (pcm && channels > 0 && (bits == 8 || bits == 16) && rate > 0)
        g_film.d = pcm, g_film.n = n / (size_t)(channels * bits / 8), g_film.ch = channels, g_film.bits = bits, g_film.step = (double)rate / g_rate;
    LEAVE;
}

static float film_sample(size_t i, int side)
{
    const uint8_t *d = g_film.d;
    i = i * (size_t)g_film.ch + (size_t)(g_film.ch > 1 ? side : 0);
    return g_film.bits == 8 ? (d[i] - 128) / 128.0f : (int16_t)(d[2 * i] | d[2 * i + 1] << 8) / 32768.0f;
}

/* ---- mixing ---- */
static float curve(float a, float b, float c, float d, float t)          /* Catmull-Rom */
{
    return b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
}

static float clip(float x)                               /* loud moments are rounded off instead of cut */
{
    float a = fabsf(x);
    return a < 0.7f ? x : (x < 0 ? -1 : 1) * (0.7f + 0.3f * tanhf((a - 0.7f) / 0.3f));
}

static void mix(float *out, int frames)
{
    static float bass;
    const float slow = 1 - expf(-1 / (0.006f * g_rate)), pace = 1 - expf(-1 / (0.012f * g_rate));
    const int d1 = (int)(2047.0 / 22050 * g_rate), d2 = (int)(1700.0 / 22050 * g_rate), d3 = (int)(1500.0 / 22050 * g_rate), m = 16383;
    int i, k, f;
    memset(out, 0, sizeof(float) * (size_t)(frames * g_out));
    for (i = 0; i < CHANNELS; i++) {
        voice *v = &g_voice[i];
        const sample *s = &g_sample[v->sound];
        float *o = out, dull = powf(0.12f, v->dull), loud = 0;
        if (!v->live || !v->heard || (g_held && g_fade < 1e-4f)) {
            if (v->live == 2)
                v->live = 0;
            continue;
        }
        for (k = 0; k < g_out; k++)
            loud += v->gain[k] + v->want[k];
        for (f = 0; f < frames; f++, o += g_out) {
            float x;
            int n = (int)v->at;
            if (loud > 1e-5f) {
                const float *p = s->s + n;
                x = curve(p[-1], p[0], p[1], p[2], (float)(v->at - n));
                v->low += (x - v->low) * dull;
                for (k = 0; k < g_out; k++)
                    v->gain[k] += (v->want[k] - v->gain[k]) * slow, o[k] += v->low * v->gain[k];
            }
            v->step += (v->want_step - v->step) * pace;
            v->at += v->step;
            if (v->at >= s->n) {
                if (v->loop)
                    v->at = fmod(v->at, s->n);
                else {
                    v->live = 0;
                    break;
                }
            }
        }
        if (v->live == 2) {
            for (loud = 0, k = 0; k < g_out; k++)
                loud += v->gain[k];
            if (loud < 1e-3f)
                v->live = 0;
        }
    }
    for (f = 0; f < frames; f++) {
        float *o = out + f * g_out, sum = 0, tune[2] = {0, 0};
        if (g_echo) {
            float l = g_tail[1][(g_tail_at - d1) & m] / 8 + g_tail[0][(g_tail_at - d2) & m] / 2;
            float r = g_tail[0][(g_tail_at - d1) & m] / 8 + g_tail[1][(g_tail_at - d3) & m] / 2;
            float il = 0, ir = 0;
            for (k = 0; k < g_out; k++)
                if (g_angle[k] != 999)
                    il += g_angle[k] <= 0 ? o[k] : 0, ir += g_angle[k] >= 0 ? o[k] : 0;
            g_tail[0][g_tail_at & m] = il + l, g_tail[1][g_tail_at & m] = ir + r, g_tail_at++;
            for (k = 0; k < g_out; k++)
                if (g_angle[k] != 999 && g_angle[k] != 0)
                    o[k] += (g_angle[k] < 0 ? l : r) * (g_out > 2 ? 0.6f : 1);
        }
        g_fade += ((g_held ? 0 : 1) - g_fade) * slow;
        if (g_song.d && !g_song.over) {
            size_t n = (size_t)g_song.at;
            if (n + 2 >= g_song.n && g_song.done)
                g_song.over = 1;
            else if (n + 2 >= g_song.n)
                g_song.at -= (double)g_song.rate / g_rate;  /* the decoder is behind: wait */
            else
                for (k = 0; k < 2; k++) {
                    float t = (float)(g_song.at - n), a = song_sample(n, k);
                    tune[k] = (a + (song_sample(n + 1, k) - a) * t) * g_tunes;
                }
            g_song.at += (double)g_song.rate / g_rate;
        }
        g_back += ((g_film.d ? 0.25f : 1) - g_back) * slow * 0.05f;
        tune[0] *= g_back, tune[1] *= g_back;
        if (g_film.d) {
            size_t n = (size_t)g_film.at;
            if (n + 2 >= g_film.n)
                g_film.d = NULL;
            else
                for (k = 0; k < 2; k++) {
                    float a = film_sample(n, k);
                    tune[k] += (a + (film_sample(n + 1, k) - a) * (float)(g_film.at - n)) * g_effects;
                }
            g_film.at += g_film.step;
        }
        for (k = 0; k < g_out; k++)
            sum += g_angle[k] == 999 ? 0 : o[k];
        bass += (sum * g_effects * g_fade - bass) * (2 * PI * 90 / g_rate);
        for (k = 0; k < g_out; k++) {
            float x = g_angle[k] == 999 ? bass * 0.5f : o[k] * g_effects * g_fade;
            if (fabsf(g_angle[k]) < 60 && g_angle[k] != 0)
                x += tune[g_angle[k] > 0];
            o[k] = clip(x);
        }
    }
}

static void speakers(int channels, unsigned mask)
{
    static const struct { unsigned bit; float angle; } place[11] = {{1, -30}, {2, 30}, {4, 0}, {8, 999}, {0x10, -145}, {0x20, 145},
        {0x40, -15}, {0x80, 15}, {0x100, 180}, {0x200, -95}, {0x400, 95}};
    int i, n = 0;
    for (i = 0; i < 11 && n < channels; i++)
        if (mask & place[i].bit)
            g_angle[n++] = place[i].angle;
    if (!(mask & 0x600))                                 /* 5.1 with "back" speakers: they stand at the sides */
        for (i = 0; i < n; i++)
            g_angle[i] = fabsf(g_angle[i]) == 145 ? g_angle[i] * 110 / 145 : g_angle[i];
    for (; n < channels; n++)
        g_angle[n] = 999;
    g_out = channels;
    for (i = 0; i < CHANNELS; i++)
        memset(g_voice[i].gain, 0, sizeof g_voice[i].gain), memset(g_voice[i].want, 0, sizeof g_voice[i].want);
    snprintf(g_kind, sizeof g_kind, channels == 2 ? "Stereo" : channels == 6 ? "5.1" : channels == 8 ? "7.1" : "%d", channels);
}

void audio_format(int channels, int rate)
{
    g_rate = rate;
    speakers(channels, channels == 8 ? 0x63f : channels == 6 ? 0x3f : 3);
}
void audio_render(float *out, int frames) { mix(out, frames); }
const char *audio_device(void) { return g_kind; }

/* ---- the device ---- */
static const GUID device_list = {0xbcde0395, 0xe52f, 0x467c, {0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e}},
    i_device_list = {0xa95664d2, 0x9614, 0x4f35, {0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6}},
    i_client = {0x1cb9ad4c, 0xdbfa, 0x4c32, {0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2}},
    i_render = {0xf294acfc, 0x3146, 0x4483, {0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2}},
    is_float = {3, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}};

static void serve(IMMDeviceEnumerator *all)              /* plays until the device goes away or another one becomes the default */
{
    IMMDevice *dev = NULL, *other;
    IAudioClient *client = NULL;
    IAudioRenderClient *render = NULL;
    WAVEFORMATEX *own = NULL;
    WAVEFORMATEXTENSIBLE w = {0};
    HANDLE ready = CreateEventA(NULL, FALSE, FALSE, NULL);
    LPWSTR id = NULL, now = NULL;
    UINT32 size, used;
    DWORD check;
    int same = 1;
    unsigned mask;
    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(all, eRender, eConsole, &dev)) || FAILED(IMMDevice_GetId(dev, &id))
        || FAILED(IMMDevice_Activate(dev, &i_client, CLSCTX_ALL, NULL, (void **)&client)) || FAILED(IAudioClient_GetMixFormat(client, &own)))
        goto done;
    mask = own->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? ((WAVEFORMATEXTENSIBLE *)own)->dwChannelMask : 0;
    w.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE, w.Format.nSamplesPerSec = own->nSamplesPerSec, w.Format.wBitsPerSample = 32;
    w.Format.nChannels = own->nChannels > 2 && own->nChannels <= MAX_OUT && mask ? own->nChannels : 2;
    if (w.Format.nChannels == 2)
        mask = 3;
    w.Format.nBlockAlign = (WORD)(w.Format.nChannels * 4), w.Format.nAvgBytesPerSec = w.Format.nSamplesPerSec * w.Format.nBlockAlign;
    w.Format.cbSize = 22, w.Samples.wValidBitsPerSample = 32, w.dwChannelMask = mask, w.SubFormat = is_float;
    if (FAILED(IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
            | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 300000, 0, &w.Format, NULL))
        || FAILED(IAudioClient_SetEventHandle(client, ready)) || FAILED(IAudioClient_GetBufferSize(client, &size))
        || FAILED(IAudioClient_GetService(client, &i_render, (void **)&render)))
        goto done;
    EnterCriticalSection(&g_lock);
    g_rate = (int)w.Format.nSamplesPerSec;
    speakers(w.Format.nChannels, mask);
    LeaveCriticalSection(&g_lock);
    if (FAILED(IAudioClient_Start(client)))
        goto done;
    for (check = GetTickCount(); !g_quit_now && same;) {
        BYTE *p;
        WaitForSingleObject(ready, 200);
        if (FAILED(IAudioClient_GetCurrentPadding(client, &used)))
            break;
        if (size > used) {
            if (FAILED(IAudioRenderClient_GetBuffer(render, size - used, &p)))
                break;
            EnterCriticalSection(&g_lock);
            mix((float *)p, (int)(size - used));
            LeaveCriticalSection(&g_lock);
            IAudioRenderClient_ReleaseBuffer(render, size - used, 0);
        }
        if (GetTickCount() - check > 1500) {
            check = GetTickCount();
            if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(all, eRender, eConsole, &other))) {
                if (SUCCEEDED(IMMDevice_GetId(other, &now)))
                    same = !wcscmp(id, now), CoTaskMemFree(now);
                IMMDevice_Release(other);
            }
        }
    }
    IAudioClient_Stop(client);
done:
    if (render) IAudioRenderClient_Release(render);
    if (client) IAudioClient_Release(client);
    if (dev) IMMDevice_Release(dev);
    if (own) CoTaskMemFree(own);
    if (id) CoTaskMemFree(id);
    CloseHandle(ready);
}

static DWORD WINAPI player(void *arg)
{
    IMMDeviceEnumerator *all;
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    if (SUCCEEDED(CoCreateInstance(&device_list, NULL, CLSCTX_ALL, &i_device_list, (void **)&all))) {
        while (!g_quit_now) {
            int i;
            serve(all);
            g_kind[0] = 0;
            for (i = 0; i < 10 && !g_quit_now; i++)
                Sleep(50);
        }
        IMMDeviceEnumerator_Release(all);
    }
    CoUninitialize();
    return 0;
}

void audio_start(void)
{
    InitializeCriticalSection(&g_lock);
    g_started = 1;
    g_thread = CreateThread(NULL, 0, player, NULL, 0, NULL);
}

void audio_quit(void)
{
    g_quit_now = 1;
    if (g_thread)
        WaitForSingleObject(g_thread, 3000);
    audio_music(NULL, 0);
}
