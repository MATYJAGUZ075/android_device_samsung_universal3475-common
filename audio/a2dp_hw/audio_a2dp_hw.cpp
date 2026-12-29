/******************************************************************************
 *
 *  Copyright 2009-2012 Broadcom Corporation
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at:
 *
 *  http://www.apache.org/licenses/2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 *
 ******************************************************************************/

/*****************************************************************************
 *
 *  Filename:      audio_a2dp_hw.cpp
 *
 *  Description:   Implements hal for bluedroid a2dp audio device
 *
 *****************************************************************************/

#define LOG_TAG "bt_a2dp_hw"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <log/log.h>
#include <stdint.h>
#include <sys/errno.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include <mutex>

#include <hardware/audio.h>
#include <hardware/hardware.h>
#include <system/audio.h>

#include "osi_compat.h"
#include "audio_a2dp_hw.h"

#define CTRL_CHAN_RETRY_COUNT 3
#define USEC_PER_SEC 1000000L
#define SOCK_SEND_TIMEOUT_MS 2000
#define SOCK_RECV_TIMEOUT_MS 5000
#define SEC_TO_MS 1000
#define SEC_TO_NS 1000000000
#define MS_TO_NS 1000000
#define DELAY_TO_NS 100000

#define MIN_DELAY_MS 100
#define MAX_DELAY_MS 1000

#define WRITE_POLL_MS 20

#define FNLOG() ALOGV("%s:%d %s: ", __FILE__, __LINE__, __func__)
#define DEBUG(fmt, args...) ALOGD("%s:%d %s: " fmt, __FILE__, __LINE__, __func__, ##args)
#define INFO(fmt, args...) ALOGI("%s:%d %s: " fmt, __FILE__, __LINE__, __func__, ##args)
#define WARN(fmt, args...) ALOGW("%s:%d %s: " fmt, __FILE__, __LINE__, __func__, ##args)
#define ERROR(fmt, args...) ALOGE("%s:%d %s: " fmt, __FILE__, __LINE__, __func__, ##args)

#define ASSERTC(cond, msg, val)                                           \
    if (!(cond)) {                                                          \
        ERROR("### ASSERT : %s line %d %s (%d) ###", __FILE__, __LINE__, msg, \
              val);                                                         \
    }

static bool enable_delay_reporting = false;

static size_t out_get_buffer_size(const struct audio_stream* stream);
static uint32_t out_get_latency(const struct audio_stream_out* stream);

static void a2dp_open_ctrl_path(struct a2dp_stream_common* common);

static int out_set_volume(struct audio_stream_out* stream, float left, float right);

static int a2dp_read_output_audio_config(struct a2dp_stream_common* common,
                                         btav_a2dp_codec_config_t* codec_config,
                                         btav_a2dp_codec_config_t* codec_capability,
                                         bool update_stream_config);

static size_t audio_a2dp_hw_stream_compute_buffer_size(
    btav_a2dp_codec_sample_rate_t codec_sample_rate,
    btav_a2dp_codec_bits_per_sample_t codec_bits_per_sample,
    btav_a2dp_codec_channel_mode_t codec_channel_mode);

static int a2dp_get_presentation_position_cmd(struct a2dp_stream_common* common,
                                              uint64_t* bytes, uint16_t* delay,
                                              struct timespec* timestamp);

static void a2dp_stream_common_init(struct a2dp_stream_common* common);
static void a2dp_stream_common_destroy(struct a2dp_stream_common* common);

static int start_audio_datapath(struct a2dp_stream_common* common);
static int stop_audio_datapath(struct a2dp_stream_common* common);
static int suspend_audio_datapath(struct a2dp_stream_common* common, bool standby);

static int out_write(struct audio_stream_out* stream, const void* buffer, size_t bytes);
static uint32_t out_get_sample_rate(const struct audio_stream* stream);
static int out_set_sample_rate(struct audio_stream* stream, uint32_t rate);
static audio_channel_mask_t out_get_channels(const struct audio_stream* stream);
static audio_format_t out_get_format(const struct audio_stream* stream);
static int out_set_format(struct audio_stream* stream, audio_format_t format);
static int out_standby(struct audio_stream* stream);
static int out_dump(const struct audio_stream* stream, int fd);
static int out_set_parameters(struct audio_stream* stream, const char* kvpairs);
static char* out_get_parameters(const struct audio_stream* stream, const char* keys);
static int out_get_presentation_position(const struct audio_stream_out* stream,
                                         uint64_t* frames,
                                         struct timespec* timestamp);
static int out_get_render_position(const struct audio_stream_out* stream,
                                   uint32_t* dsp_frames);
static int out_add_audio_effect(const struct audio_stream* stream, effect_handle_t effect);
static int out_remove_audio_effect(const struct audio_stream* stream, effect_handle_t effect);

static uint32_t in_get_sample_rate(const struct audio_stream* stream);
static int in_set_sample_rate(struct audio_stream* stream, uint32_t rate);
static size_t in_get_buffer_size(const struct audio_stream* stream);
static audio_channel_mask_t in_get_channels(const struct audio_stream* stream);
static audio_format_t in_get_format(const struct audio_stream* stream);
static int in_set_format(struct audio_stream* stream, audio_format_t format);
static int in_standby(struct audio_stream* stream);
static int in_dump(const struct audio_stream* stream, int fd);
static int in_set_parameters(struct audio_stream* stream, const char* kvpairs);
static char* in_get_parameters(const struct audio_stream* stream, const char* keys);

static int adev_open(const struct hw_module_t* module, const char* name,
                     struct hw_device_t** device);
static int adev_close(struct hw_device_t* device);
static uint32_t adev_init_check(const struct hw_device_t* device);
static int adev_set_voice_volume(struct audio_hw_device* dev, float volume);
static int adev_set_master_volume(struct audio_hw_device* dev, float volume);
static int adev_set_mode(struct audio_hw_device* dev, int mode);
static int adev_set_mic_mute(struct audio_hw_device* dev, bool state);
static int adev_get_mic_mute(const struct audio_hw_device* dev, bool* state);
static int adev_set_parameters(struct audio_hw_device* dev, const char* kvpairs);
static char* adev_get_parameters(const struct audio_hw_device* dev, const char* keys);
static int adev_get_input_buffer_size(const struct audio_hw_device* dev,
                                      const struct audio_config* config,
                                      uint32_t* size_in_frames);
static int adev_open_output_stream(struct audio_hw_device* dev,
                                   audio_io_handle_t handle,
                                   audio_devices_t devices,
                                   audio_output_flags_t flags,
                                   struct audio_config* config,
                                   struct audio_stream_out** stream_out);
static void adev_close_output_stream(struct audio_hw_device* dev,
                                     struct audio_stream_out* stream);
static int adev_open_input_stream(struct audio_hw_device* dev,
                                  audio_io_handle_t handle,
                                  audio_devices_t devices,
                                  struct audio_config* config,
                                  struct audio_stream_in** stream_in);
static void adev_close_input_stream(struct audio_hw_device* dev,
                                    struct audio_stream_in* stream);
static int adev_dump(struct audio_hw_device* dev, int fd);

static struct hw_module_methods_t hal_module_methods = {
    .open = adev_open,
};

struct hw_module_t HAL_MODULE_INFO_SYM = {
    .common = {
        .tag = HARDWARE_MODULE_TAG,
        .module_api_version = AUDIO_MODULE_API_VERSION_1_0,
        .hal_api_version = HARDWARE_HAL_API_VERSION,
        .id = AUDIO_HARDWARE_MODULE_ID,
        .name = "A2DP HW HAL",
        .author = "Samsung Electronics",
        .methods = &hal_module_methods,
    },
};

static pthread_mutex_t adev_lock = PTHREAD_MUTEX_INITIALIZER;

static int out_set_volume(struct audio_stream_out* stream, float left, float right) {
    FNLOG();
    return -ENOSYS;
}

static uint32_t out_get_sample_rate(const struct audio_stream* stream) {
    struct a2dp_stream_out* out = (struct a2dp_stream_out*)stream;
    DEBUG("rate %" PRIu32, out->common.cfg.rate);
    return out->common.cfg.rate;
}

static int out_set_sample_rate(struct audio_stream* stream, uint32_t rate) {
    struct a2dp_stream_out* out = (struct a2dp_stream_out*)stream;
    DEBUG("out_set_sample_rate : %" PRIu32, rate);
    out->common.cfg.rate = rate;
    return 0;
}

static size_t out_get_buffer_size(const struct audio_stream* stream) {
    struct a2dp_stream_out* out = (struct a2dp_stream_out*)stream;
    const size_t period_size = out->common.buffer_sz / AUDIO_STREAM_OUTPUT_BUFFER_PERIODS;
    DEBUG("socket buffer size: %zu  period size: %zu", out->common.buffer_sz, period_size);
    return period_size;
}

static audio_channel_mask_t out_get_channels(const struct audio_stream* stream) {
    struct a2dp_stream_out* out = (struct a2dp_stream_out*)stream;
    DEBUG("channels 0x%" PRIx32, out->common.cfg.channel_mask);
    return (audio_channel_mask_t)out->common.cfg.channel_mask;
}

static audio_format_t out_get_format(const struct audio_stream* stream) {
    struct a2dp_stream_out* out = (struct a2dp_stream_out*)stream;
    DEBUG("format 0x%x", out->common.cfg.format);
    return (audio_format_t)out->common.cfg.format;
}

static int out_set_format(struct audio_stream* stream, audio_format_t format) {
    DEBUG("setting format not yet supported (0x%x)", format);
    return -ENOSYS;
}

static int out_standby(struct audio_stream* stream) {
    struct a2dp_stream_out* out = (struct a2dp_stream_out*)stream;
    FNLOG();
    return suspend_audio_datapath(&out->common, true);
}

static int out_dump(const struct audio_stream* stream, int fd) {
    FNLOG();
    return 0;
}

static int out_set_parameters(struct audio_stream* stream, const char* kvpairs) {
    struct a2dp_stream_out* out = (struct a2dp_stream_out*)stream;
    INFO("state %d kvpairs %s", out->common.state, kvpairs);
    return 0;
}

static char* out_get_parameters(const struct audio_stream* stream, const char* keys) {
    FNLOG();
    return strdup("");
}

static uint32_t out_get_latency(const struct audio_stream_out* stream) {
    struct a2dp_stream_out* out = (struct a2dp_stream_out*)stream;
    FNLOG();
    int latency_us = ((out->common.buffer_sz * 1000) /
                      audio_stream_out_frame_size(&out->stream) / out->common.cfg.rate) * 1000;
    return (latency_us / 1000) + 200;
}

static int out_get_presentation_position(const struct audio_stream_out* stream,
                                         uint64_t* frames,
                                         struct timespec* timestamp) {
    struct a2dp_stream_out* out = (struct a2dp_stream_out*)stream;
    FNLOG();
    uint64_t latency_frames = (uint64_t)out_get_latency(stream) * out->common.cfg.rate / 1000;
    if (out->frames_presented >= latency_frames) {
        clock_gettime(CLOCK_MONOTONIC, timestamp);
        *frames = out->frames_presented - latency_frames;
        return 0;
    }
    return -EWOULDBLOCK;
}

static int out_get_render_position(const struct audio_stream_out* stream,
                                   uint32_t* dsp_frames) {
    struct a2dp_stream_out* out = (struct a2dp_stream_out*)stream;
    FNLOG();
    uint64_t latency_frames = (uint64_t)out_get_latency(stream) * out->common.cfg.rate / 1000;
    if (out->frames_rendered >= latency_frames) {
        *dsp_frames = (uint32_t)(out->frames_rendered - latency_frames);
    } else {
        *dsp_frames = 0;
    }
    return 0;
}

static int out_add_audio_effect(const struct audio_stream* stream, effect_handle_t effect) {
    FNLOG();
    return 0;
}

static int out_remove_audio_effect(const struct audio_stream* stream, effect_handle_t effect) {
    FNLOG();
    return 0;
}

static uint32_t in_get_sample_rate(const struct audio_stream* stream) {
    struct a2dp_stream_in* in = (struct a2dp_stream_in*)stream;
    FNLOG();
    return in->common.cfg.rate;
}

static int in_set_sample_rate(struct audio_stream* stream, uint32_t rate) {
    struct a2dp_stream_in* in = (struct a2dp_stream_in*)stream;
    FNLOG();
    if (in->common.cfg.rate > 0 && in->common.cfg.rate == rate) return 0;
    return -1;
}

static size_t in_get_buffer_size(const struct audio_stream* stream) {
    FNLOG();
    return 320;
}

static audio_channel_mask_t in_get_channels(const struct audio_stream* stream) {
    struct a2dp_stream_in* in = (struct a2dp_stream_in*)stream;
    FNLOG();
    return (audio_channel_mask_t)in->common.cfg.channel_mask;
}

static audio_format_t in_get_format(const struct audio_stream* stream) {
    FNLOG();
    return AUDIO_FORMAT_PCM_16_BIT;
}

static int in_set_format(struct audio_stream* stream, audio_format_t format) {
    FNLOG();
    if (format == AUDIO_FORMAT_PCM_16_BIT) return 0;
    return -1;
}

static int in_standby(struct audio_stream* stream) {
    FNLOG();
    return 0;
}

static int in_dump(const struct audio_stream* stream, int fd) {
    FNLOG();
    return 0;
}

static int in_set_parameters(struct audio_stream* stream, const char* kvpairs) {
    FNLOG();
    return 0;
}

static char* in_get_parameters(const struct audio_stream* stream, const char* keys) {
    FNLOG();
    return strdup("");
}

static int adev_set_voice_volume(struct audio_hw_device* dev, float volume) {
    return 0;
}

static int adev_set_master_volume(struct audio_hw_device* dev, float volume) {
    return 0;
}

static int adev_set_mode(struct audio_hw_device* dev, int mode) {
    return 0;
}

static int adev_set_mic_mute(struct audio_hw_device* dev, bool state) {
    return 0;
}

static int adev_get_mic_mute(const struct audio_hw_device* dev, bool* state) {
    *state = false;
    return 0;
}

static int adev_set_parameters(struct audio_hw_device* dev, const char* kvpairs) {
    return 0;
}

static char* adev_get_parameters(const struct audio_hw_device* dev, const char* keys) {
    return strdup("");
}

static int adev_get_input_buffer_size(const struct audio_hw_device* dev,
                                      const struct audio_config* config,
                                      uint32_t* size_in_frames) {
    *size_in_frames = 320;
    return 0;
}

static int adev_dump(struct audio_hw_device* dev, int fd) {
    return 0;
}

static void a2dp_stream_common_init(struct a2dp_stream_common* common) {
    FNLOG();
    common->mutex = new std::recursive_mutex();
    common->ctrl_fd = AUDIO_SKT_DISCONNECTED;
    common->audio_fd = AUDIO_SKT_DISCONNECTED;
    common->state = AUDIO_A2DP_STATE_STOPPED;
    common->buffer_sz = AUDIO_STREAM_OUTPUT_BUFFER_SZ;
}

static void a2dp_stream_common_destroy(struct a2dp_stream_common* common) {
    FNLOG();
    delete common->mutex;
    common->mutex = NULL;
}

static int start_audio_datapath(struct a2dp_stream_common* common) {
    INFO("state %d", common->state);
    int oldstate = common->state;
    common->state = AUDIO_A2DP_STATE_STARTING;

    int a2dp_status = a2dp_command(common, A2DP_CTRL_CMD_START);
    if (a2dp_status < 0) {
        ERROR("Audiopath start failed (status %d)", a2dp_status);
        common->state = (a2dp_state_t)oldstate;
        return -1;
    }

    if (common->audio_fd == AUDIO_SKT_DISCONNECTED) {
        common->audio_fd = skt_connect(A2DP_DATA_PATH, common->buffer_sz);
        if (common->audio_fd < 0) {
            ERROR("Audiopath start failed - error opening data socket");
            common->state = (a2dp_state_t)oldstate;
            return -1;
        }
    }
    common->state = AUDIO_A2DP_STATE_STARTED;
    enable_delay_reporting = false;
    return 0;
}

static int stop_audio_datapath(struct a2dp_stream_common* common) {
    int oldstate = common->state;
    INFO("state %d", common->state);
    common->state = AUDIO_A2DP_STATE_STOPPING;

    if (a2dp_command(common, A2DP_CTRL_CMD_STOP) < 0) {
        ERROR("audiopath stop failed");
        common->state = (a2dp_state_t)oldstate;
        return -1;
    }

    common->state = AUDIO_A2DP_STATE_STOPPED;
    skt_disconnect(common->audio_fd);
    common->audio_fd = AUDIO_SKT_DISCONNECTED;
    return 0;
}

static int suspend_audio_datapath(struct a2dp_stream_common* common, bool standby) {
    INFO("state %d", common->state);
    if (common->state == AUDIO_A2DP_STATE_STOPPING) return -1;
    if (a2dp_command(common, A2DP_CTRL_CMD_SUSPEND) < 0) return -1;
    if (standby) common->state = AUDIO_A2DP_STATE_STANDBY;
    else common->state = AUDIO_A2DP_STATE_SUSPENDED;
    skt_disconnect(common->audio_fd);
    common->audio_fd = AUDIO_SKT_DISCONNECTED;
    return 0;
}

static void a2dp_open_ctrl_path(struct a2dp_stream_common* common) {
    int i;
    if (common->ctrl_fd != AUDIO_SKT_DISCONNECTED) return;
    for (i = 0; i < CTRL_CHAN_RETRY_COUNT; i++) {
        if ((common->ctrl_fd = skt_connect(A2DP_CTRL_PATH,
                                           AUDIO_STREAM_CONTROL_OUTPUT_BUFFER_SZ)) >= 0) {
            if (check_a2dp_ready(common) == 0) break;
            ERROR("error : a2dp not ready, wait 250 ms and retry");
            usleep(250000);
            skt_disconnect(common->ctrl_fd);
            common->ctrl_fd = AUDIO_SKT_DISCONNECTED;
        }
        usleep(250000);
    }
}

static ssize_t out_write(struct audio_stream_out* stream, const void* buffer,
                         size_t bytes) {
    struct a2dp_stream_out* out = (struct a2dp_stream_out*)stream;
    int sent = -1;
    size_t write_bytes = bytes;

    DEBUG("write %zu bytes (fd %d)", bytes, out->common.audio_fd);

    std::unique_lock<std::recursive_mutex> lock(*static_cast<std::recursive_mutex*>(out->common.mutex));
    if (out->common.state == AUDIO_A2DP_STATE_SUSPENDED ||
        out->common.state == AUDIO_A2DP_STATE_STOPPING) {
        DEBUG("stream suspended or closing");
        goto finish;
    }

    if ((out->common.state == AUDIO_A2DP_STATE_STOPPED) ||
        (out->common.state == AUDIO_A2DP_STATE_STANDBY)) {
        if (start_audio_datapath(&out->common) < 0) {
            goto finish;
        }
    } else if (out->common.state != AUDIO_A2DP_STATE_STARTED) {
        ERROR("stream not in stopped or standby");
        goto finish;
    }

    lock.unlock();
    sent = skt_write(out->common.audio_fd, buffer, write_bytes);
    lock.lock();

    if (sent == -1) {
        skt_disconnect(out->common.audio_fd);
        out->common.audio_fd = AUDIO_SKT_DISCONNECTED;
        out->common.state = AUDIO_A2DP_STATE_STOPPED;
        goto finish;
    }

finish:;
    const size_t frames = bytes / audio_stream_out_frame_size(stream);
    out->frames_rendered += frames;
    out->frames_presented += frames;
    lock.unlock();

    if (sent == -1) {
        const int us_delay = calc_audiotime_usec(out->common.cfg, bytes);
        DEBUG("emulate a2dp write delay (%d us)", us_delay);
        usleep(us_delay);
    }
    return bytes;
}

static int adev_open_output_stream(struct audio_hw_device* dev,
                                   audio_io_handle_t handle,
                                   audio_devices_t devices,
                                   audio_output_flags_t flags,
                                   struct audio_config* config,
                                   struct audio_stream_out** stream_out) {
    struct a2dp_audio_device* adev = (struct a2dp_audio_device*)dev;
    struct a2dp_stream_out* out;

    INFO("adev_open_output_stream: devices=%08x", devices);

    out = (struct a2dp_stream_out*)calloc(1, sizeof(struct a2dp_stream_out));
    if (!out) return -ENOMEM;

    out->stream.common.get_sample_rate = out_get_sample_rate;
    out->stream.common.set_sample_rate = out_set_sample_rate;
    out->stream.common.get_buffer_size = out_get_buffer_size;
    out->stream.common.get_channels = out_get_channels;
    out->stream.common.get_format = out_get_format;
    out->stream.common.set_format = out_set_format;
    out->stream.common.standby = out_standby;
    out->stream.common.dump = out_dump;
    out->stream.common.set_parameters = out_set_parameters;
    out->stream.common.get_parameters = out_get_parameters;
    out->stream.common.add_audio_effect = out_add_audio_effect;
    out->stream.common.remove_audio_effect = out_remove_audio_effect;
    out->stream.common.get_presentation_position = out_get_presentation_position;

    out->stream.get_latency = out_get_latency;
    out->stream.set_volume = out_set_volume;
    out->stream.write = out_write;
    out->stream.get_render_position = out_get_render_position;

    a2dp_stream_common_init(&out->common);
    out->common.cfg.rate = config->sample_rate;
    out->common.cfg.channel_mask = config->channel_mask;
    out->common.cfg.format = config->format;
    out->common.cfg.is_stereo_to_mono = false;

    *stream_out = &out->stream.common;
    return 0;
}

static void adev_close_output_stream(struct audio_hw_device* dev,
                                     struct audio_stream_out* stream) {
    struct a2dp_stream_out* out = (struct a2dp_stream_out*)stream;
    INFO("adev_close_output_stream");
    stop_audio_datapath(&out->common);
    a2dp_stream_common_destroy(&out->common);
    free(out);
}

static int adev_open_input_stream(struct audio_hw_device* dev,
                                  audio_io_handle_t handle,
                                  audio_devices_t devices,
                                  struct audio_config* config,
                                  struct audio_stream_in** stream_in) {
    struct a2dp_audio_device* adev = (struct a2dp_audio_device*)dev;
    struct a2dp_stream_in* in;

    INFO("adev_open_input_stream: devices=%08x", devices);

    in = (struct a2dp_stream_in*)calloc(1, sizeof(struct a2dp_stream_in));
    if (!in) return -ENOMEM;

    in->stream.common.get_sample_rate = in_get_sample_rate;
    in->stream.common.set_sample_rate = in_set_sample_rate;
    in->stream.common.get_buffer_size = in_get_buffer_size;
    in->stream.common.get_channels = in_get_channels;
    in->stream.common.get_format = in_get_format;
    in->stream.common.set_format = in_set_format;
    in->stream.common.standby = in_standby;
    in->stream.common.dump = in_dump;
    in->stream.common.set_parameters = in_set_parameters;
    in->stream.common.get_parameters = in_get_parameters;
    in->stream.common.add_audio_effect = NULL;
    in->stream.common.remove_audio_effect = NULL;
    in->stream.common.get_presentation_position = NULL;

    a2dp_stream_common_init(&in->common);
    in->common.cfg.rate = config->sample_rate;
    in->common.cfg.channel_mask = config->channel_mask;
    in->common.cfg.format = config->format;

    *stream_in = &in->stream.common;
    return 0;
}

static void adev_close_input_stream(struct audio_hw_device* dev,
                                    struct audio_stream_in* stream) {
    struct a2dp_stream_in* in = (struct a2dp_stream_in*)stream;
    INFO("adev_close_input_stream");
    a2dp_stream_common_destroy(&in->common);
    free(in);
}

static int adev_close(struct hw_device_t* device) {
    struct a2dp_audio_device* adev = (struct a2dp_audio_device*)device;
    if (adev->mutex) delete adev->mutex;
    free(adev);
    return 0;
}

static int adev_open(const struct hw_module_t* module, const char* name,
                     struct hw_device_t** device) {
    struct a2dp_audio_device* adev;

    INFO("adev_open: name=%s", name ? name : "(null)");

    adev = (struct a2dp_audio_device*)calloc(1, sizeof(struct a2dp_audio_device));
    if (!adev) return -ENOMEM;

    adev->device.common.tag = HARDWARE_DEVICE_TAG;
    adev->device.common.version = AUDIO_DEVICE_API_VERSION_2_0;
    adev->device.common.module = const_cast<hw_module_t*>(module);
    adev->device.common.close = adev_close;

    adev->dev.init_check = adev_init_check;
    adev->dev.set_voice_volume = adev_set_voice_volume;
    adev->dev.set_master_volume = adev_set_master_volume;
    adev->dev.set_mode = adev_set_mode;
    adev->dev.set_mic_mute = adev_set_mic_mute;
    adev->dev.get_mic_mute = adev_get_mic_mute;
    adev->dev.set_parameters = adev_set_parameters;
    adev->dev.get_parameters = adev_get_parameters;
    adev->dev.get_input_buffer_size = adev_get_input_buffer_size;
    adev->dev.open_output_stream = adev_open_output_stream;
    adev->dev.close_output_stream = adev_close_output_stream;
    adev->dev.open_input_stream = adev_open_input_stream;
    adev->dev.close_input_stream = adev_close_input_stream;
    adev->dev.dump = adev_dump;

    adev->mutex = new std::recursive_mutex();
    adev->input = NULL;
    adev->output = NULL;

    *device = &adev->device.common;
    return 0;
}

static uint32_t adev_init_check(const struct hw_device_t* device) {
    return 0;
}
