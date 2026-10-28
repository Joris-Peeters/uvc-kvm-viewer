// Audio passthrough: plays the capture card's own recording device on the default output.
// It runs on SDL's audio threads.
#ifndef AUDIO_H
#define AUDIO_H

#include <stddef.h>

typedef struct audio audio;

typedef struct {
    char recording[128]; // SDL's name of the matched recording device
    char playback[128];
    int rate, channels;
} audio_status;

// Finds the recording device of the card by its ALSA card id or USB product name, and starts
// playing it. Returns nullptr and writes a message to err if there is no match or SDL audio
// fails.
audio *audio_open(const char *alsa_id, const char *usb_name, char *err, size_t err_len);

void audio_close(audio *a);

void audio_get_status(audio *a, audio_status *out);

#endif
