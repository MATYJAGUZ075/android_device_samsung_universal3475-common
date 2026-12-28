#include "audio_a2dp_hw.h"
#include "osi_compat.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>
#include <unordered_map>
#include <string>

#include <log/log.h>

#define LOG_TAG "bt_a2dp_hw_utils"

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

static size_t out_get_buffer_size(const struct audio_stream* stream);
static uint32_t out_get_latency(const struct audio_stream_out* stream);

static void hash_map_utils_dump_string_keys_string_values(
    std::unordered_map<std::string, std::string>& map) {
    for (const auto& ptr : map) {
        INFO("key: '%s' value: '%s'\n", ptr.first.c_str(), ptr.second.c_str());
    }
}

static void ts_log(UNUSED_ATTR const char* tag, UNUSED_ATTR int val,
                   struct timespec* pprev_opt) {
    struct timespec now;
    static struct timespec prev = {0, 0};
    unsigned long long now_us;
    unsigned long long diff_us;

    clock_gettime(CLOCK_MONOTONIC, &now);

    now_us = now.tv_sec * 1000000LL + now.tv_nsec / 1000;

    if (pprev_opt) {
        diff_us = (now.tv_sec - prev.tv_sec) * 1000000LL +
                  (now.tv_nsec - prev.tv_nsec) / 1000;
        *pprev_opt = now;
        DEBUG("[%s] ts %08lld, *diff %08lld, val %d", tag, now_us, diff_us, val);
    } else {
        diff_us = (now.tv_sec - prev.tv_sec) * 1000000LL +
                  (now.tv_nsec - prev.tv_nsec) / 1000;
        prev = now;
        DEBUG("[%s] ts %08lld, diff %08lld, val %d", tag, now_us, diff_us, val);
    }
}

static int calc_audiotime_usec(struct a2dp_config cfg, int bytes) {
    int chan_count = 1;
    if (cfg.channel_mask == AUDIO_CHANNEL_OUT_STEREO) chan_count = 2;
    int bytes_per_sample = 2;

    return (
        int)(((int64_t)bytes * (1000000LL / (chan_count * bytes_per_sample))) /
             cfg.rate);
}

static int skt_connect(const char* path, size_t buffer_sz) {
    int ret;
    int skt_fd;
    int len;

    INFO("connect to %s (sz %zu)", path, buffer_sz);

    skt_fd = socket(AF_LOCAL, SOCK_STREAM, 0);

    if (osi_socket_local_client_connect(
            skt_fd, path, 0, SOCK_STREAM) < 0) {
        ERROR("failed to connect (%s)", strerror(errno));
        close(skt_fd);
        return -1;
    }

    len = (int)buffer_sz;
    ret = setsockopt(skt_fd, SOL_SOCKET, SO_SNDBUF, (char*)&len, (int)sizeof(len));
    if (ret < 0) ERROR("setsockopt failed (%s)", strerror(errno));

    ret = setsockopt(skt_fd, SOL_SOCKET, SO_RCVBUF, (char*)&len, (int)sizeof(len));
    if (ret < 0) ERROR("setsockopt failed (%s)", strerror(errno));

    struct timeval tv;
    tv.tv_sec = 2;
    tv.tv_usec = 0;
    ret = setsockopt(skt_fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    if (ret < 0) ERROR("setsockopt failed (%s)", strerror(errno));

    tv.tv_sec = 5;
    tv.tv_usec = 0;
    ret = setsockopt(skt_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    if (ret < 0) ERROR("setsockopt failed (%s)", strerror(errno));

    INFO("connected to stack fd = %d", skt_fd);

    return skt_fd;
}

static int skt_read(int fd, void* p, size_t len) {
    ssize_t read;
    FNLOG();
    ts_log("skt_read recv", len, NULL);
    read = recv(fd, p, len, MSG_NOSIGNAL);
    if (read == -1) ERROR("read failed with errno=%d\n", errno);
    return (int)read;
}

static int skt_write(int fd, const void* p, size_t len) {
    ssize_t sent;
    FNLOG();
    ts_log("skt_write", len, NULL);
    sent = send(fd, p, len, MSG_NOSIGNAL);
    if (sent == -1) {
        ERROR("write failed with error(%s)", strerror(errno));
        return -1;
    }
    return (int)sent;
}

static int skt_disconnect(int fd) {
    INFO("fd %d", fd);
    if (fd != AUDIO_SKT_DISCONNECTED) {
        shutdown(fd, SHUT_RDWR);
        close(fd);
    }
    return 0;
}

static int a2dp_ctrl_receive(struct a2dp_stream_common* common, void* buffer,
                             size_t length) {
    ssize_t ret;
    int i;
    for (i = 0;; i++) {
        ret = recv(common->ctrl_fd, buffer, length, MSG_NOSIGNAL);
        if (ret > 0) break;
        if (ret == 0) {
            ERROR("receive control data failed: peer closed");
            break;
        }
        if (errno != EWOULDBLOCK && errno != EAGAIN) {
            ERROR("receive control data failed: error(%s)", strerror(errno));
            break;
        }
        if (i == 2) {
            ERROR("receive control data failed: max retry count");
            break;
        }
        INFO("receive control data failed (%s), retrying", strerror(errno));
    }
    if (ret <= 0) {
        skt_disconnect(common->ctrl_fd);
        common->ctrl_fd = AUDIO_SKT_DISCONNECTED;
    }
    return ret;
}

static int a2dp_ctrl_send(struct a2dp_stream_common* common, const void* buffer,
                          size_t length) {
    ssize_t sent;
    size_t remaining = length;
    int i;
    if (length == 0) return 0;
    for (i = 0;; i++) {
        sent = send(common->ctrl_fd, buffer, remaining, MSG_NOSIGNAL);
        if (sent == (ssize_t)remaining) {
            remaining = 0;
            break;
        }
        if (sent > 0) {
            buffer = (static_cast<const char*>(buffer) + sent);
            remaining -= sent;
            continue;
        }
        if (sent < 0) {
            if (errno != EWOULDBLOCK && errno != EAGAIN) {
                ERROR("send control data failed: error(%s)", strerror(errno));
                break;
            }
            INFO("send control data failed (%s), retrying", strerror(errno));
        }
        if (i >= 2) {
            ERROR("send control data failed: max retry count");
            break;
        }
    }
    if (remaining > 0) {
        skt_disconnect(common->ctrl_fd);
        common->ctrl_fd = AUDIO_SKT_DISCONNECTED;
        return -1;
    }
    return length;
}

static int a2dp_command(struct a2dp_stream_common* common, int cmd) {
    char ack;
    DEBUG("A2DP COMMAND %d", cmd);
    if (common->ctrl_fd == AUDIO_SKT_DISCONNECTED) {
        return -1;
    }
    ssize_t sent = send(common->ctrl_fd, &cmd, 1, MSG_NOSIGNAL);
    if (sent == -1) {
        ERROR("cmd failed (%s): command=%d", strerror(errno), cmd);
        skt_disconnect(common->ctrl_fd);
        common->ctrl_fd = AUDIO_SKT_DISCONNECTED;
        return -1;
    }
    if (a2dp_ctrl_receive(common, &ack, 1) < 0) {
        ERROR("A2DP COMMAND %d: no ACK", cmd);
        return -1;
    }
    DEBUG("A2DP COMMAND %d DONE STATUS %d", cmd, ack);
    if (ack != A2DP_CTRL_ACK_SUCCESS) {
        ERROR("A2DP COMMAND %d error %d", cmd, ack);
        return -1;
    }
    return 0;
}

static int check_a2dp_ready(struct a2dp_stream_common* common) {
    if (a2dp_command(common, A2DP_CTRL_CMD_CHECK_READY) < 0) {
        ERROR("check a2dp ready failed");
        return -1;
    }
    return 0;
}

static const char* audio_a2dp_hw_dump_ctrl_event(int cmd) {
    switch (cmd) {
        case A2DP_CTRL_CMD_CHECK_READY: return "CHECK_READY";
        case A2DP_CTRL_CMD_START: return "START";
        case A2DP_CTRL_CMD_STOP: return "STOP";
        case A2DP_CTRL_CMD_SUSPEND: return "SUSPEND";
        default: return "UNKNOWN";
    }
}
