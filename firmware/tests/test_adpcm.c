// SPDX-License-Identifier: Apache-2.0
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jz_adpcm.h"

int main(void)
{
    uint8_t frame[JZ_AUDIO_FRAME_BYTES] = { 0 };
    int16_t original[JZ_AUDIO_FRAME_SAMPLES] = { 0 };
    int16_t decoded[JZ_AUDIO_FRAME_SAMPLES];

    // Independent vector. 7 increases the predictor by 11 and advances the
    // index from 0 to 8. At step 16 the next code 1 adds 6.
    frame[4] = 0x17;
    assert(jz_adpcm_decode(frame, decoded));
    assert(decoded[0] == 0 && decoded[1] == 11 && decoded[2] == 17);

    for (size_t i = 0; i < JZ_AUDIO_FRAME_SAMPLES; ++i) {
        original[i] = -257;
    }
    jz_adpcm_encode(original, frame);
    assert(frame[0] == 0xff && frame[1] == 0xfe && frame[2] == 0 && frame[3] == 0);
    assert(jz_adpcm_decode(frame, decoded));
    assert(memcmp(original, decoded, sizeof(original)) == 0);

    for (size_t i = 0; i < JZ_AUDIO_FRAME_SAMPLES; ++i) {
        int phase = (int)(i % 40);
        original[i] = (int16_t)(((phase < 20 ? phase : 40 - phase) - 10) * 600);
    }
    jz_adpcm_encode(original, frame);
    assert(jz_adpcm_decode(frame, decoded));
    int total_error = 0;
    for (size_t i = 0; i < JZ_AUDIO_FRAME_SAMPLES; ++i) {
        total_error += abs((int)original[i] - decoded[i]);
    }
    assert(total_error < 200 * JZ_AUDIO_FRAME_SAMPLES);

    uint8_t index = frame[2];
    frame[2] = 89;
    assert(!jz_adpcm_decode(frame, decoded));
    frame[2] = index;
    frame[3] = 1;
    assert(!jz_adpcm_decode(frame, decoded));
    frame[3] = 0;
    frame[JZ_AUDIO_FRAME_BYTES - 1] |= 0x80;
    assert(!jz_adpcm_decode(frame, decoded));

    puts("IMA ADPCM frame vectors and malformed headers passed");
    return 0;
}
