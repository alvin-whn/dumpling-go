// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdint.h>

enum {
    JZ_WIRE_VERSION = 1,
    JZ_WIRE_CODEC_IMA_ADPCM = 1,
    JZ_WIRE_AUDIO_HEADER = 5,
    JZ_WIRE_TEXT_MAX = 512,
    JZ_WIRE_CONTROL_MAX = 9,
};

enum {
    JZ_HELLO_AUTOMATIC_SOURCE = 0x01,
    JZ_HELLO_PHONE_CLOCK = 0x02,
    JZ_SOURCE_MANDARIN = 0,
    JZ_SOURCE_TARGET = 1,
    JZ_SOURCE_AUTOMATIC = 2,
};

enum {
    JZ_CMD_HELLO = 0x01,
    JZ_CMD_UPLOAD_CREDIT = 0x02,
    JZ_CMD_RESULT_LENGTHS = 0x10,
    JZ_CMD_TEXT_CHUNK = 0x11,
    JZ_CMD_PLAY_BEGIN = 0x12,
    JZ_CMD_CANCEL = 0x13,
    JZ_CMD_TEXT_ONLY = 0x14,
    JZ_CMD_CLOCK_SET = 0x15,
    JZ_NOTIFY_HELLO = 0x81,
    JZ_NOTIFY_BEGIN = 0x82,
    JZ_NOTIFY_CAPTURE_END = 0x83,
    JZ_NOTIFY_CANCEL = 0x84,
    JZ_NOTIFY_PLAY_CREDIT = 0x85,
    JZ_NOTIFY_DONE = 0x86,
    JZ_NOTIFY_HELLO_REJECT = 0x87,
    JZ_NOTIFY_CLOCK_REQUEST = 0x88,
};

enum {
    JZ_CANCEL_USER = 1,
    JZ_CANCEL_LINK = 2,
    JZ_CANCEL_AUDIO = 3,
    JZ_CANCEL_WIRE = 4,
    JZ_CANCEL_TIMEOUT = 5,
};

static inline uint16_t jz_wire_u16(const uint8_t *bytes)
{
    return (uint16_t)(bytes[0] | ((uint16_t)bytes[1] << 8));
}

static inline void jz_wire_put_u16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

static inline uint32_t jz_wire_u32(const uint8_t *bytes)
{
    return (uint32_t)jz_wire_u16(bytes) | ((uint32_t)jz_wire_u16(bytes + 2) << 16);
}
