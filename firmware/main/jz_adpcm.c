// SPDX-License-Identifier: Apache-2.0
#include "jz_adpcm.h"

#include <stddef.h>

static const int step_table[] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
    34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
    157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544,
    598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707,
    1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635,
    13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};

static const int index_delta[] = { -1, -1, -1, -1, 2, 4, 6, 8 };

enum {
    MAX_INDEX = sizeof(step_table) / sizeof(step_table[0]) - 1,
    HEADER_BYTES = 4,
};

static void apply_code(unsigned code, int *predictor, int *index)
{
    int step = step_table[*index];
    int difference = step >> 3;
    if (code & 4) {
        difference += step;
    }
    if (code & 2) {
        difference += step >> 1;
    }
    if (code & 1) {
        difference += step >> 2;
    }
    int sample = *predictor + ((code & 8) ? -difference : difference);
    if (sample < INT16_MIN) {
        sample = INT16_MIN;
    }
    if (sample > INT16_MAX) {
        sample = INT16_MAX;
    }
    *predictor = sample;

    int updated = *index + index_delta[code & 7];
    if (updated < 0) {
        updated = 0;
    }
    if (updated > MAX_INDEX) {
        updated = MAX_INDEX;
    }
    *index = updated;
}

void jz_adpcm_encode(const int16_t pcm[JZ_AUDIO_FRAME_SAMPLES],
                     uint8_t frame[JZ_AUDIO_FRAME_BYTES])
{
    int predictor = pcm[0];
    int difference = pcm[1] - predictor;
    if (difference < 0) {
        difference = -difference;
    }
    int index = 0;
    while (index < MAX_INDEX && step_table[index] < difference) {
        index++;
    }
    uint16_t first = (uint16_t)predictor;
    frame[0] = (uint8_t)first;
    frame[1] = (uint8_t)(first >> 8);
    frame[2] = (uint8_t)index;
    frame[3] = 0;

    for (size_t sample = 1; sample < JZ_AUDIO_FRAME_SAMPLES; ++sample) {
        int step = step_table[index];
        int residual = pcm[sample] - predictor;
        unsigned code = 0;
        if (residual < 0) {
            code = 8;
            residual = -residual;
        }
        if (residual >= step) {
            code |= 4;
            residual -= step;
        }
        if (residual >= (step >> 1)) {
            code |= 2;
            residual -= step >> 1;
        }
        if (residual >= (step >> 2)) {
            code |= 1;
        }
        size_t packed = HEADER_BYTES + (sample - 1) / 2;
        if (sample & 1) {
            frame[packed] = (uint8_t)code;
        } else {
            frame[packed] |= (uint8_t)(code << 4);
        }
        apply_code(code, &predictor, &index);
    }
}

bool jz_adpcm_frame_valid(const uint8_t frame[JZ_AUDIO_FRAME_BYTES])
{
    return frame[2] <= MAX_INDEX && frame[3] == 0 && (frame[JZ_AUDIO_FRAME_BYTES - 1] & 0xf0) == 0;
}

bool jz_adpcm_decode(const uint8_t frame[JZ_AUDIO_FRAME_BYTES],
                     int16_t pcm[JZ_AUDIO_FRAME_SAMPLES])
{
    if (!jz_adpcm_frame_valid(frame)) {
        return false;
    }
    int index = frame[2];
    unsigned first = frame[0] | ((unsigned)frame[1] << 8);
    int predictor = first >= 32768 ? (int)first - 65536 : (int)first;
    pcm[0] = (int16_t)predictor;
    for (size_t sample = 1; sample < JZ_AUDIO_FRAME_SAMPLES; ++sample) {
        unsigned packed = frame[HEADER_BYTES + (sample - 1) / 2];
        unsigned code = (sample & 1) ? packed & 15 : packed >> 4;
        apply_code(code, &predictor, &index);
        pcm[sample] = (int16_t)predictor;
    }
    return true;
}
