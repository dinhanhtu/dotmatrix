/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#define _POSIX_C_SOURCE 200809L
#include "dotmatrix.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

float audio_rms_s16(const int16_t *samples, size_t count) {
    if (!samples || count == 0)
        return 0.0f;
    double sum = 0.0;
    for (size_t i = 0; i < count; i++) {
        double v = (double)samples[i] / 32768.0;
        sum += v * v;
    }
    return (float)sqrt(sum / (double)count);
}

static float env_level;
static float env_avg;
static float beat_cooldown;
static float rhythm_hold;

static void reset_dsp(void) {
    env_level = 0.0f;
    env_avg = 0.0f;
    beat_cooldown = 0.0f;
    rhythm_hold = 0.0f;
}

static void step_dsp(float dt, float inst, float *out_level, int *out_beat) {
    if (dt < 0.001f) dt = 0.001f;
    if (dt > 0.25f) dt = 0.25f;

    /* Noise gate: stay completely quiet when no audio is playing. */
    float gated = inst < 0.012f ? 0.0f : inst;
    float shaped = gated > 0.0f ? clampf(sqrtf(clampf(gated, 0.0f, 1.0f)) * 1.35f, 0.0f, 1.0f) : 0.0f;
    if (shaped > env_level)
        env_level += (shaped - env_level) * 0.55f;
    else
        env_level *= expf(-dt * 8.0f);

    env_avg += (shaped - env_avg) * (1.0f - expf(-dt * 2.5f));
    if (beat_cooldown > 0.0f)
        beat_cooldown -= dt;

    int beat = 0;
    if (shaped > 0.0f) {
        rhythm_hold += dt;
        if (beat_cooldown <= 0.0f &&
            (shaped > env_avg * 1.28f + 0.05f || (rhythm_hold >= 0.45f && shaped > 0.14f))) {
            beat = 1;
            beat_cooldown = 0.18f;
            rhythm_hold = 0.0f;
        }
    } else if (env_level < 0.03f) {
        rhythm_hold = 0.0f;
    }

    if (out_level) *out_level = env_level;
    if (out_beat) *out_beat = beat;
}

#ifdef _WIN32

#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>

/* mingw-w64 only forward-declares IAudioMeterInformation (no IID, no method
 * macros), so declare the slice of it we call. The vtable is a prefix of the
 * real one: IUnknown, then GetPeakValue. */
typedef struct dm_meter dm_meter;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(dm_meter *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(dm_meter *);
    ULONG (STDMETHODCALLTYPE *Release)(dm_meter *);
    HRESULT (STDMETHODCALLTYPE *GetPeakValue)(dm_meter *, float *);
} dm_meter_vtbl;
struct dm_meter { const dm_meter_vtbl *lpVtbl; };

static const GUID IID_dm_meter = {0xC02216F6, 0x8C67, 0x4B5B,
                                  {0x9D, 0x00, 0xD0, 0x08, 0xE7, 0x3E, 0x00, 0x64}};

static dm_meter *meter;
static int com_init;

int audio_start(void) {
    if (meter)
        return 0;
    reset_dsp();
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr))
        com_init = 1;

    IMMDeviceEnumerator *en = NULL;
    IMMDevice *dev = NULL;
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                          &IID_IMMDeviceEnumerator, (void **)&en);
    if (FAILED(hr) || !en)
        goto fail;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev);
    if (FAILED(hr) || !dev)
        goto fail;
    hr = IMMDevice_Activate(dev, &IID_dm_meter, CLSCTX_ALL, NULL, (void **)&meter);
    if (FAILED(hr))
        meter = NULL;
fail:
    if (dev) IMMDevice_Release(dev);
    if (en) IMMDeviceEnumerator_Release(en);
    return meter ? 0 : -1;
}

void audio_stop(void) {
    if (meter) {
        meter->lpVtbl->Release(meter);
        meter = NULL;
    }
    if (com_init) {
        CoUninitialize();
        com_init = 0;
    }
    reset_dsp();
}

int audio_poll(float dt, float *out_level, int *out_beat, float *bands) {
    (void)bands;
    float peak = 0.0f;
    if (meter)
        meter->lpVtbl->GetPeakValue(meter, &peak);
    step_dsp(dt, peak, out_level, out_beat);
    return 0;
}

#else

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static int cap_fd = -1;
static pid_t cap_pid = -1;
static int cava_on;

static int find_in_path(const char *name, char *out, size_t cap) {
    const char *path = getenv("PATH");
    if (!path)
        return 0;
    const char *p = path;
    while (*p) {
        const char *colon = strchr(p, ':');
        size_t len = colon ? (size_t)(colon - p) : strlen(p);
        if (len > 0 && len + 1 + strlen(name) + 1 <= cap) {
            memcpy(out, p, len);
            out[len] = '/';
            strcpy(out + len + 1, name);
            if (access(out, X_OK) == 0)
                return 1;
        }
        if (!colon)
            break;
        p = colon + 1;
    }
    return 0;
}

static int rms_start(void) {
    if (cap_fd >= 0)
        return 0;
    reset_dsp();

    char bin[PATH_MAX];
    int mode = -1; /* 0 = pw-cat, 1 = parec */
    if (find_in_path("pw-cat", bin, sizeof bin))
        mode = 0;
    else if (find_in_path("parec", bin, sizeof bin))
        mode = 1;
    else
        return -1;

    int pfd[2];
    if (pipe(pfd) != 0)
        return -1;

    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return -1;
    }
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        if (pfd[1] != STDOUT_FILENO)
            close(pfd[1]);
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO)
                close(devnull);
        }
        if (mode == 0) {
            char *argv[] = {
                bin, "-r", "--format", "s16", "--rate", "16000", "--channels", "1",
                "-P", "stream.capture.sink=true", "--latency", "20ms", "-", NULL
            };
            execv(bin, argv);
        } else {
            char *argv[] = {
                bin, "--raw", "--format=s16le", "--rate=16000", "--channels=1",
                "--device=@DEFAULT_MONITOR@", NULL
            };
            execv(bin, argv);
        }
        _exit(127);
    }

    close(pfd[1]);
    int fl = fcntl(pfd[0], F_GETFL, 0);
    if (fl >= 0)
        fcntl(pfd[0], F_SETFL, fl | O_NONBLOCK);
    cap_fd = pfd[0];
    cap_pid = pid;
    return 0;
}

/* cava gives a spectrum; without it we read the raw stream and only get loudness. */
int audio_start(void) {
    if (cava_on || cap_fd >= 0)
        return 0;
    reset_dsp();
    char bin[PATH_MAX];
    if (find_in_path("cava", bin, sizeof bin) && cava_start(bin) == 0) {
        cava_on = 1;
        return 0;
    }
    return rms_start();
}

void audio_stop(void) {
    cava_stop();
    cava_on = 0;
    if (cap_fd >= 0) {
        close(cap_fd);
        cap_fd = -1;
    }
    if (cap_pid > 0) {
        kill(cap_pid, SIGTERM);
        waitpid(cap_pid, NULL, 0);
        cap_pid = -1;
    }
    reset_dsp();
}

int audio_poll(float dt, float *out_level, int *out_beat, float *bands) {
    if (cava_on) {
        int r = cava_poll(bands);
        if (r >= 0) {
            step_dsp(dt, cava_energy(bands), out_level, out_beat);
            return 1;
        }
        cava_stop(); /* it quit (no audio server?): carry on without a spectrum */
        cava_on = 0;
        rms_start();
    }
    float inst = 0.0f;
    if (cap_fd >= 0) {
        int16_t buf[1024];
        size_t last_samples = 0;
        for (;;) {
            ssize_t n = read(cap_fd, buf, sizeof buf);
            if (n > 0) {
                last_samples = (size_t)n / sizeof(int16_t);
            } else if (n == 0) {
                audio_stop();
                break;
            } else {
                if (errno == EINTR)
                    continue;
                break;
            }
        }
        if (last_samples > 0)
            inst = audio_rms_s16(buf, last_samples);
        else
            inst = 0.0f;
    }
    step_dsp(dt, inst, out_level, out_beat);
    return 0;
}

#endif
