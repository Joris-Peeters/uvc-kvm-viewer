#include "audio.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

#include "util.h"

#define MAX_LATENCY_MS 80 // more than this queued for playback is dropped

struct audio {
    SDL_AudioStream *rec, *play;
    int max_queued; // bytes
    audio_status status;
};

// Moves what was recorded to the playback stream. Runs on SDL's recording thread.
static void on_recorded(void *ctx, SDL_AudioStream *stream, int additional, int total) {
    (void)total;
    audio *a = ctx;
    uint8_t buf[4096];
    while (additional > 0) {
        int n = SDL_GetAudioStreamData(stream, buf, additional < (int)sizeof buf ? additional : (int)sizeof buf);
        if (n <= 0)
            break;
        // The output clock drifts against the card's: catch up instead of building up delay.
        if (SDL_GetAudioStreamQueued(a->play) > a->max_queued)
            SDL_ClearAudioStream(a->play);
        SDL_PutAudioStreamData(a->play, buf, n);
        additional -= n;
    }
}

static bool contains(const char *haystack, const char *needle) {
    if (!*needle)
        return false;
    size_t n = SDL_strlen(needle);
    for (const char *p = haystack; *p; p++)
        if (!SDL_strncasecmp(p, needle, n))
            return true;
    return false;
}

// The recording device whose name has the USB product name, or else the ALSA card id.
static SDL_AudioDeviceID find_device(const char *alsa_id, const char *usb_name) {
    int count = 0;
    SDL_AudioDeviceID *ids = SDL_GetAudioRecordingDevices(&count);
    if (!ids)
        return 0;
    SDL_AudioDeviceID found = 0;
    for (int pass = 0; pass < 2 && !found; pass++)
        for (int i = 0; i < count && !found; i++) {
            const char *name = SDL_GetAudioDeviceName(ids[i]);
            if (name && contains(name, pass == 0 ? usb_name : alsa_id))
                found = ids[i];
        }
    SDL_free(ids);
    return found;
}

audio *audio_open(const char *alsa_id, const char *usb_name, char *err, size_t err_len) {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_snprintf(err, err_len, "Audio: %s", SDL_GetError());
        return nullptr;
    }
    audio *a = xcalloc(1, sizeof *a);
    SDL_AudioDeviceID dev = find_device(alsa_id, usb_name);
    if (!dev) {
        SDL_snprintf(err, err_len, "Audio: no recording device found for the capture card");
        goto fail;
    }
    SDL_AudioSpec spec;
    if (!SDL_GetAudioDeviceFormat(dev, &spec, nullptr)) {
        SDL_snprintf(err, err_len, "Audio: %s", SDL_GetError());
        goto fail;
    }
    a->play = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!a->play) {
        SDL_snprintf(err, err_len, "Audio output: %s", SDL_GetError());
        goto fail;
    }
    a->max_queued = spec.freq * spec.channels * (int)SDL_AUDIO_BYTESIZE(spec.format) * MAX_LATENCY_MS / 1000;
    a->rec = SDL_OpenAudioDeviceStream(dev, &spec, on_recorded, a);
    if (!a->rec) {
        SDL_snprintf(err, err_len, "Audio input: %s", SDL_GetError());
        goto fail;
    }
    copy_str(a->status.recording, sizeof a->status.recording, SDL_GetAudioDeviceName(dev));
    const char *out = SDL_GetAudioDeviceName(SDL_GetAudioStreamDevice(a->play));
    copy_str(a->status.playback, sizeof a->status.playback, out ? out : "default");
    a->status.rate = spec.freq;
    a->status.channels = spec.channels;
    SDL_ResumeAudioStreamDevice(a->play);
    SDL_ResumeAudioStreamDevice(a->rec);
    return a;

fail:
    audio_close(a);
    return nullptr;
}

void audio_close(audio *a) {
    if (!a)
        return;
    if (a->rec)
        SDL_DestroyAudioStream(a->rec);
    if (a->play)
        SDL_DestroyAudioStream(a->play);
    free(a);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void audio_get_status(audio *a, audio_status *out) {
    *out = a->status;
}
