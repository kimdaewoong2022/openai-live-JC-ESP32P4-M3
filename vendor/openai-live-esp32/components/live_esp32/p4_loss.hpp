// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 kimdaewoong2022
#pragma once
#include <cstdint>

// The P4 esp_audio_codec archive exports this public libopus C ABI. Use one
// decoder for normal packets, in-band repair and packet loss concealment.
// An esp_opus_dec_handle is not a libopus decoder.
extern "C" {
struct OpusDecoder;
OpusDecoder *opus_decoder_create(int32_t rate, int channels, int *error);
void opus_decoder_destroy(OpusDecoder *decoder);
int opus_decode(OpusDecoder *, const unsigned char *, int32_t bytes,
                int16_t *pcm, int capacity, int fec);
}

namespace p4_audio {
struct Stamp {
  uint32_t timestamp;
  uint16_t sequence;
  bool valid;
};

// Only bridge gaps in an established 20 ms stream. An elapsed wall clock,
// DTX pause, packet reordering or a reset alone must never add speech.
// Timestamp and sequence wrap independently.
inline unsigned missing(Stamp previous, Stamp next, int previous_samples) {
  if (!previous.valid || !next.valid || previous_samples != 480)
    return 0;
  uint16_t distance = uint16_t(next.sequence - previous.sequence);
  if (distance < 2 || distance > 13)
    return 0;
  return uint32_t(next.timestamp - previous.timestamp) == 960u * distance
             ? distance - 1 : 0;
}
} // namespace p4_audio
