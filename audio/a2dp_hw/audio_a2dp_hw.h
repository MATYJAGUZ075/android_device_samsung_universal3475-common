#ifndef AUDIO_A2DP_HW_H
#define AUDIO_A2DP_HW_H

#include <hardware/audio.h>
#include <hardware/hardware.h>

#include "hardware/bt_av.h"

#define AUDIO_SKT_DISCONNECTED -1

#define A2DP_CTRL_PATH "/data/misc/bluedroid/.a2dp_ctrl"
#define A2DP_DATA_PATH "/data/misc/bluedroid/.a2dp_data"

#define AUDIO_STREAM_CONTROL_OUTPUT_BUFFER_SZ 4096
#define AUDIO_STREAM_OUTPUT_BUFFER_SZ 32768
#define AUDIO_STREAM_OUTPUT_BUFFER_PERIODS 2

#define A2DP_CTRL_CMD_CHECK_READY 0
#define A2DP_CTRL_CMD_START 1
#define A2DP_CTRL_CMD_STOP 2
#define A2DP_CTRL_CMD_SUSPEND 3

#define A2DP_CTRL_GET_INPUT_AUDIO_CONFIG 10
#define A2DP_CTRL_GET_OUTPUT_AUDIO_CONFIG 11
#define A2DP_CTRL_SET_OUTPUT_AUDIO_CONFIG 12
#define A2DP_CTRL_GET_PRESENTATION_POSITION 13

#define A2DP_CTRL_ACK_SUCCESS 0
#define A2DP_CTRL_ACK_INCALL_FAILURE -1

typedef enum {
    AUDIO_A2DP_STATE_STARTING,
    AUDIO_A2DP_STATE_STARTED,
    AUDIO_A2DP_STATE_STOPPING,
    AUDIO_A2DP_STATE_STOPPED,
    AUDIO_A2DP_STATE_SUSPENDED,
    AUDIO_A2DP_STATE_STANDBY
} a2dp_state_t;

struct a2dp_stream_common;

int skt_connect(const char* path, size_t buffer_sz);
int skt_disconnect(int fd);
int skt_write(int fd, const void* p, size_t len);
int skt_read(int fd, void* p, size_t len);
int a2dp_command(struct a2dp_stream_common* common, int cmd);
int check_a2dp_ready(struct a2dp_stream_common* common);

struct a2dp_config {
    uint32_t rate;
    audio_channel_mask_t channel_mask;
    bool is_stereo_to_mono;
    int format;
};

struct a2dp_stream_common {
    void *mutex;
    int ctrl_fd;
    int audio_fd;
    size_t buffer_sz;
    struct a2dp_config cfg;
    a2dp_state_t state;
};

struct a2dp_stream_out {
    struct audio_stream_out stream;
    struct a2dp_stream_common common;
    uint64_t frames_presented;
    uint64_t frames_rendered;
};

struct a2dp_stream_in {
    struct audio_stream_in stream;
    struct a2dp_stream_common common;
};

struct a2dp_audio_device {
    struct audio_hw_device device;
    void *mutex;
    struct a2dp_stream_in *input;
    struct a2dp_stream_out *output;
};

typedef struct {
    uint32_t sample_rate;
    uint32_t channel_count;
} tA2DP_SAMPLE_RATE_CHANNEL;

#endif /* AUDIO_A2DP_HW_H */
