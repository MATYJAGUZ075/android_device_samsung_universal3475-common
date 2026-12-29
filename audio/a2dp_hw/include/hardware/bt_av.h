#ifndef _HARDWARE_BT_AV_H
#define _HARDWARE_BT_AV_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BTAV_A2DP_CODEC_SAMPLE_RATE_NONE = 0,
    BTAV_A2DP_CODEC_SAMPLE_RATE_8000 = 1 << 0,
    BTAV_A2DP_CODEC_SAMPLE_RATE_11025 = 1 << 1,
    BTAV_A2DP_CODEC_SAMPLE_RATE_12000 = 1 << 2,
    BTAV_A2DP_CODEC_SAMPLE_RATE_16000 = 1 << 3,
    BTAV_A2DP_CODEC_SAMPLE_RATE_22050 = 1 << 4,
    BTAV_A2DP_CODEC_SAMPLE_RATE_24000 = 1 << 5,
    BTAV_A2DP_CODEC_SAMPLE_RATE_32000 = 1 << 6,
    BTAV_A2DP_CODEC_SAMPLE_RATE_44100 = 1 << 7,
    BTAV_A2DP_CODEC_SAMPLE_RATE_48000 = 1 << 8,
    BTAV_A2DP_CODEC_SAMPLE_RATE_88200 = 1 << 9,
    BTAV_A2DP_CODEC_SAMPLE_RATE_96000 = 1 << 10,
    BTAV_A2DP_CODEC_SAMPLE_RATE_176400 = 1 << 11,
    BTAV_A2DP_CODEC_SAMPLE_RATE_192000 = 1 << 12,
} btav_a2dp_codec_sample_rate_t;

typedef enum {
    BTAV_A2DP_CODEC_BITS_PER_SAMPLE_NONE = 0,
    BTAV_A2DP_CODEC_BITS_PER_SAMPLE_16 = 1 << 0,
    BTAV_A2DP_CODEC_BITS_PER_SAMPLE_24 = 1 << 1,
    BTAV_A2DP_CODEC_BITS_PER_SAMPLE_32 = 1 << 2,
} btav_a2dp_codec_bits_per_sample_t;

typedef enum {
    BTAV_A2DP_CODEC_CHANNEL_MODE_NONE = 0,
    BTAV_A2DP_CODEC_CHANNEL_MODE_MONO = 1 << 0,
    BTAV_A2DP_CODEC_CHANNEL_MODE_STEREO = 1 << 1,
} btav_a2dp_codec_channel_mode_t;

typedef struct {
    btav_a2dp_codec_sample_rate_t sample_rate;
    btav_a2dp_codec_bits_per_sample_t bits_per_sample;
    btav_a2dp_codec_channel_mode_t channel_mode;
} btav_a2dp_codec_config_t;

#ifdef __cplusplus
}
#endif

#endif /* _HARDWARE_BT_AV_H */
