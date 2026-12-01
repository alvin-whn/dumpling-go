// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    JZ_AUDIO_FRAME_SAMPLES = 320,
    JZ_AUDIO_FRAME_BYTES = 164,
};

void jz_adpcm_encode(const int16_t pcm[JZ_AUDIO_FRAME_SAMPLES],
                     uint8_t frame[JZ_AUDIO_FRAME_BYTES]);
bool jz_adpcm_frame_valid(const uint8_t frame[JZ_AUDIO_FRAME_BYTES]);
bool jz_adpcm_decode(const uint8_t frame[JZ_AUDIO_FRAME_BYTES],
                     int16_t pcm[JZ_AUDIO_FRAME_SAMPLES]);
